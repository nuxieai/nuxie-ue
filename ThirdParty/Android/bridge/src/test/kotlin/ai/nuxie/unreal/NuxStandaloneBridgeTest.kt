package ai.nuxie.unreal

import android.app.Activity
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], manifest = Config.NONE)
class NuxStandaloneBridgeTest {
  @Test fun outboxPreservesStandaloneTrafficAcrossCloudShutdown() {
    val box = NuxieOutbox()
    assertTrue(box.admit("cloud-req", "trigger"))
    assertTrue(box.admit("nux-req", "nuxPreload"))
    assertTrue(box.admit("shutdown-req", "shutdown"))
    val standaloneEvent = """{"standalone":true,"name":"nuxOutcome","payload":{"sessionId":"s1","kind":"exited"}}"""
    assertTrue(box.offer(standaloneEvent))
    assertTrue(box.offer("""{"requestId":"nux-req","result":null}"""))
    assertTrue(box.offer("""{"requestId":"shutdown-req","result":null}"""))

    assertEquals("""{"requestId":"nux-req","result":null}""", box.poll())
    assertEquals("""{"requestId":"shutdown-req","result":null}""", box.poll())
    assertEquals(standaloneEvent, box.poll())
    assertFalse(box.offer("""{"requestId":"cloud-req","result":null}"""))
  }

  @Test fun standalonePreloadBypassesCloudSessionGuard() {
    val activity = Robolectric.buildActivity(Activity::class.java).create().get()
    val messages = mutableListOf<String>()
    val runtime = NuxieUnrealRuntime(activity, object : NuxieUnrealRuntime.Callback {
      override fun onMessage(message: String): Boolean {
        messages.add(message)
        return true
      }
    })
    val request = JSONObject(mapOf(
      "requestId" to "standalone-1",
      "method" to "nuxPreload",
      "arguments" to mapOf("sourceJson" to """{"kind":"app_bundle","name":"nonexistent_standalone_bundle"}"""),
    )).toString()
    runtime.dispatch(request)
    val deadline = System.currentTimeMillis() + 5_000L
    while (messages.isEmpty() && System.currentTimeMillis() < deadline) {
      shadowOf(activity.mainLooper).idle()
      Thread.sleep(10)
    }
    assertEquals(1, messages.size)
    val reply = JSONObject(messages[0])
    assertEquals("standalone-1", reply.getString("requestId"))
    assertTrue(reply.has("error"))
    assertNotEquals("sessionExpired", reply.getJSONObject("error").getString("code"))
  }

  @Test fun outboxAlwaysDeliversTerminalOutcomeEvenWhenStandaloneEventsFull() {
    val box = NuxieOutbox()
    for (i in 0 until 256) {
      assertTrue(box.offer("""{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"r$i"}}"""))
    }
    assertFalse(box.offer("""{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"overflow"}}"""))
    val outcome = """{"standalone":true,"name":"nuxOutcome","payload":{"sessionId":"s1","kind":"exited"}}"""
    assertTrue(box.offer(outcome))
    var sawOutcome = false
    while (box.hasMessages()) {
      if (box.poll() == outcome) sawOutcome = true
    }
    assertTrue(sawOutcome)
  }

  @Test fun outboxPurgesCanceledStoreAndAwaitedExternOnOutcomeWhileKeepingSends() {
    val box = NuxieOutbox()
    val storeReq = """{"standalone":true,"name":"nuxStoreRequest","payload":{"requestId":"st-1","sessionId":"s1","operation":"purchase"}}"""
    val awaitedExtern = """{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"ex-1","sessionId":"s1","kind":"source","awaited":true}}"""
    val sendExtern = """{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"ex-2","sessionId":"s1","kind":"send","awaited":false}}"""
    val otherStoreReq = """{"standalone":true,"name":"nuxStoreRequest","payload":{"requestId":"st-2","sessionId":"s2","operation":"purchase"}}"""
    val outcome = """{"standalone":true,"name":"nuxOutcome","payload":{"sessionId":"s1","kind":"dismissed"}}"""

    assertTrue(box.offer(storeReq))
    assertTrue(box.offer(awaitedExtern))
    assertTrue(box.offer(sendExtern))
    assertTrue(box.offer(otherStoreReq))
    assertTrue(box.offer(outcome))

    // Late store and awaited extern events offered AFTER nuxOutcome are fenced.
    val lateStoreReq = """{"standalone":true,"name":"nuxStoreRequest","payload":{"requestId":"st-late","sessionId":"s1","operation":"purchase"}}"""
    val lateAwaited = """{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"ex-late-src","sessionId":"s1","kind":"source","awaited":true}}"""
    val lateSend = """{"standalone":true,"name":"nuxExternCall","payload":{"requestId":"ex-late-send","sessionId":"s1","kind":"send","awaited":false}}"""
    assertTrue(box.offer(lateStoreReq))
    assertTrue(box.offer(lateAwaited))
    assertTrue(box.offer(lateSend))

    val drained = mutableListOf<String>()
    while (box.hasMessages()) {
      box.poll()?.let { drained.add(it) }
    }
    assertFalse(storeReq in drained)
    assertFalse(awaitedExtern in drained)
    assertFalse(lateStoreReq in drained)
    assertFalse(lateAwaited in drained)
    assertTrue(sendExtern in drained)
    assertTrue(lateSend in drained)
    assertTrue(otherStoreReq in drained)
    assertTrue(outcome in drained)
    assertEquals(outcome, drained.first())
  }

  @Test fun outboxKeepsStandaloneCompletionsOutOfCloudCheckoutSlots() {
    val box = NuxieOutbox()
    for (i in 0 until 64) {
      assertTrue(box.admit("cloud-$i", "trigger"))
      assertTrue(box.admit("nux-ext-$i", "completeNuxExternCall"))
    }
    assertTrue(box.admit("purchase-done", "completePurchase"))
    assertTrue(box.admit("restore-done", "completeRestore"))
  }
}
