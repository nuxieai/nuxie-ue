package ai.nuxie.unreal

import ai.nuxie.nux.NuxCachePolicy
import ai.nuxie.nux.NuxColorSchemeMode
import ai.nuxie.nux.NuxError
import ai.nuxie.nux.NuxExternResult
import ai.nuxie.nux.NuxFailureCode
import ai.nuxie.nux.NuxOutcome
import ai.nuxie.nux.NuxPresentationMode
import ai.nuxie.nux.NuxSource
import ai.nuxie.nux.NuxStoreError
import ai.nuxie.nux.NuxStoreOfferKind
import ai.nuxie.nux.NuxStorePurchaseStatus
import ai.nuxie.nux.NuxTrustPolicy
import ai.nuxie.nux.NuxValue
import ai.nuxie.nux.bridge.NuxBridgeEvent
import ai.nuxie.nux.bridge.NuxBridgeWire
import android.app.Activity
import kotlinx.coroutines.runBlocking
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
  companion object {
    private const val RFC8032_PUBLIC_KEY = "nuxpub1:11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo="
  }

  private fun assertBridgeErrorCode(expectedCode: String, block: () -> Unit) {
    try {
      block()
      fail("Expected error code '$expectedCode'")
    } catch (error: Throwable) {
      val (code, _) = UnrealNuxStandaloneBridge.errorCodeAndMessage(error)
      assertEquals(expectedCode, code)
    }
  }

  private fun nestedListJson(depth: Int): String {
    var current = """{"t":"null"}"""
    repeat(depth) {
      current = """{"t":"list","v":[$current]}"""
    }
    return current
  }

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

  // MARK: - Canonical Wire Conformance (nux-bridge-conformance.json)

  @Test fun wireConformanceSourcesAndTrustPolicies() {
    assertTrue(NuxBridgeWire.parseSourceJson("""{"kind":"app_bundle","name":"intro.nux"}""") is NuxSource.Asset)
    assertTrue(
      NuxBridgeWire.parseSourceJson(
        """{"kind":"archive","path":"/var/mobile/nux/intro.nux","trust":{"kind":"signed","publicKeys":[{"key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"com.example.onboarding"}}""",
      ) is NuxSource.Archive,
    )
    assertTrue(
      NuxBridgeWire.parseSourceJson(
        """{"kind":"directory","path":"/var/mobile/nux/intro","trust":{"kind":"development"}}""",
      ) is NuxSource.Directory,
    )

    val remoteSigned = NuxBridgeWire.parseSourceJson(
      """{"kind":"remote","url":"https://cdn.example.com/bundles/intro.nux","trust":{"kind":"signed","publicKeys":[{"id":"rfc8032-v1","key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"com.example.onboarding","minimumVersion":2,"enforceExpiration":true,"clockSkewToleranceMs":300000,"enforceMonotonicVersion":true,"antiRollbackTrustDomain":"com.example.prod.v1","watermarkStoragePath":"/tmp/nux/anti-rollback.json"},"cachePolicy":"cache_first_then_refresh"}""",
    ) as NuxSource.Remote
    assertEquals(NuxCachePolicy.CACHE_FIRST_THEN_REFRESH, remoteSigned.cachePolicy)
    val signedTrust = remoteSigned.trust as NuxTrustPolicy.Signed
    assertEquals("com.example.onboarding", signedTrust.bundleId)
    assertEquals(2L, signedTrust.minimumVersion)
    assertTrue(signedTrust.enforceMonotonicVersion)
    assertEquals("com.example.prod.v1", signedTrust.antiRollbackTrustDomain)
    assertEquals("/tmp/nux/anti-rollback.json", signedTrust.watermarkStoreFile?.path)

    val remoteUnsigned = NuxBridgeWire.parseSourceJson(
      """{"kind":"remote","url":"https://cdn.example.com/bundles/preview.nux","trust":{"kind":"unsigned_remote_unsafe"},"cachePolicy":"network_first_with_fallback"}""",
    ) as NuxSource.Remote
    assertEquals(NuxTrustPolicy.UnsignedRemoteUnsafe, remoteUnsigned.trust)
    assertEquals(NuxCachePolicy.NETWORK_FIRST_WITH_FALLBACK, remoteUnsigned.cachePolicy)

    val remoteLoopback = NuxBridgeWire.parseSourceJson(
      """{"kind":"remote","url":"http://127.0.0.1:4173/intro.nux","trust":{"kind":"development","allowLoopbackHttp":true},"cachePolicy":"cache_only"}""",
    ) as NuxSource.Remote
    assertEquals(NuxTrustPolicy.Development(allowLoopbackHttp = true), remoteLoopback.trust)
    assertEquals(NuxCachePolicy.CACHE_ONLY, remoteLoopback.cachePolicy)

    val remoteDisallowedLoopback = NuxBridgeWire.parseSourceJson(
      """{"kind":"remote","url":"http://127.0.0.1:4173/intro.nux","trust":{"kind":"development","allowLoopbackHttp":false},"cachePolicy":"cache_first_then_refresh"}""",
    ) as NuxSource.Remote
    assertEquals(NuxTrustPolicy.Development(allowLoopbackHttp = false), remoteDisallowedLoopback.trust)

    val invalidSources = listOf(
      """{"name":"intro.nux"}""" to "invalidArgument",
      """{"kind":"data","bytes":"UEsDBAoAAAAAAA=="}""" to "invalidArgument",
      """{"kind":"app_bundle","name":""}""" to "invalidArgument",
      """{"kind":"directory","path":"","trust":{"kind":"development"}}""" to "invalidArgument",
      """{"kind":"archive","path":"/tmp/intro.nux"}""" to "invalidTrustPolicy",
      """{"kind":"remote","url":"","trust":{"kind":"signed","publicKeys":[{"key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"com.example.onboarding"}}""" to "invalidURL",
    )
    for ((raw, expectedCode) in invalidSources) {
      assertBridgeErrorCode(expectedCode) { NuxBridgeWire.parseSourceJson(raw) }
    }

    val invalidTrusts = listOf(
      """{}""" to "invalidTrustPolicy",
      """{"kind":"allow_anything"}""" to "invalidTrustPolicy",
      """{"kind":"signed","publicKeys":[],"bundleId":"com.example.app"}""" to "invalidTrustPolicy",
      """{"kind":"signed","publicKeys":[{"id":"bad","key":"not-a-valid-ed25519-key"}],"bundleId":"com.example.app"}""" to "invalidPublicKey",
      """{"kind":"signed","publicKeys":[{"key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"   "}""" to "invalidTrustPolicy",
      """{"kind":"signed","publicKeys":[{"key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"com.example.app","minimumVersion":0}""" to "invalidTrustPolicy",
      """{"kind":"signed","publicKeys":[{"key":"$RFC8032_PUBLIC_KEY"}],"bundleId":"com.example.app","enforceMonotonicVersion":true,"antiRollbackTrustDomain":12345}""" to "invalidTrustPolicy",
    )
    for ((raw, expectedCode) in invalidTrusts) {
      assertBridgeErrorCode(expectedCode) { NuxBridgeWire.parseTrustPolicyJson(raw) }
    }
  }

  @Test fun wireConformanceEnums() {
    assertEquals(NuxCachePolicy.CACHE_FIRST_THEN_REFRESH, NuxBridgeWire.parseCachePolicy("cache_first_then_refresh"))
    assertEquals(NuxCachePolicy.NETWORK_FIRST_WITH_FALLBACK, NuxBridgeWire.parseCachePolicy("network_first_with_fallback"))
    assertEquals(NuxCachePolicy.CACHE_ONLY, NuxBridgeWire.parseCachePolicy("cache_only"))
    for (bad in listOf("", "cacheFirstThenRefresh", "no_cache")) {
      assertBridgeErrorCode("invalidArgument") { NuxBridgeWire.parseCachePolicy(bad) }
    }

    assertEquals(NuxPresentationMode.AUTOMATIC, NuxBridgeWire.parsePresentationMode("automatic"))
    assertEquals(NuxPresentationMode.INLINE_ONLY, NuxBridgeWire.parsePresentationMode("inline_only"))
    assertEquals(NuxPresentationMode.NATIVE_MODALS, NuxBridgeWire.parsePresentationMode("native_modals"))
    assertBridgeErrorCode("unsupportedOperation") {
      NuxBridgeWire.parsePresentationMode("inline_only", allowInlineOnly = false)
    }
    for (bad in listOf("", "inlineOnly", "fullscreen")) {
      assertBridgeErrorCode("invalidArgument") { NuxBridgeWire.parsePresentationMode(bad) }
    }

    assertEquals(NuxColorSchemeMode.SYSTEM, NuxBridgeWire.parseColorScheme("system"))
    assertEquals(NuxColorSchemeMode.LIGHT, NuxBridgeWire.parseColorScheme("light"))
    assertEquals(NuxColorSchemeMode.DARK, NuxBridgeWire.parseColorScheme("dark"))
    for (bad in listOf("", "DARK", "auto")) {
      assertBridgeErrorCode("invalidArgument") { NuxBridgeWire.parseColorScheme(bad) }
    }
  }

  @Test fun wireConformanceNuxValuesValidAndInvalid() {
    val validVectors = listOf(
      """{"t":"null"}""" to NuxValue.Null,
      """{"t":"bool","v":true}""" to NuxValue.Bool(true),
      """{"t":"bool","v":false}""" to NuxValue.Bool(false),
      """{"t":"number","v":0}""" to NuxValue.Number(0.0),
      """{"t":"number","v":42}""" to NuxValue.Number(42.0),
      """{"t":"number","v":-17}""" to NuxValue.Number(-17.0),
      """{"t":"number","v":3.14159}""" to NuxValue.Number(3.14159),
      """{"t":"number","v":-0.25}""" to NuxValue.Number(-0.25),
      """{"t":"string","v":""}""" to NuxValue.StringValue(""),
      """{"t":"string","v":"Hello Nuxie 🌍"}""" to NuxValue.StringValue("Hello Nuxie 🌍"),
      """{"t":"duration_ms","v":5000}""" to NuxValue.DurationMillis(5000L),
      """{"t":"duration_ms","v":-250}""" to NuxValue.DurationMillis(-250L),
      """{"t":"moment_ms","v":1735689600000}""" to NuxValue.MomentMillis(1735689600000L),
      """{"t":"list","v":[{"t":"number","v":1},{"t":"string","v":"two"},{"t":"bool","v":true},{"t":"null"}]}""" to
        NuxValue.ListValue(listOf(NuxValue.Number(1.0), NuxValue.StringValue("two"), NuxValue.Bool(true), NuxValue.Null)),
      """{"t":"record","v":{"enabled":{"t":"bool","v":true},"count":{"t":"number","v":3},"label":{"t":"string","v":"pro"}}}""" to
        NuxValue.Record(mapOf("enabled" to NuxValue.Bool(true), "count" to NuxValue.Number(3.0), "label" to NuxValue.StringValue("pro"))),
      """{"t":"record","v":{"user":{"t":"record","v":{"id":{"t":"string","v":"usr_42"},"scores":{"t":"list","v":[{"t":"number","v":-10},{"t":"number","v":99.5}]},"joinedAt":{"t":"moment_ms","v":1735689600000}}},"retryAfter":{"t":"duration_ms","v":1500}}}""" to
        NuxValue.Record(
          mapOf(
            "user" to NuxValue.Record(
              mapOf(
                "id" to NuxValue.StringValue("usr_42"),
                "scores" to NuxValue.ListValue(listOf(NuxValue.Number(-10.0), NuxValue.Number(99.5))),
                "joinedAt" to NuxValue.MomentMillis(1735689600000L),
              ),
            ),
            "retryAfter" to NuxValue.DurationMillis(1500L),
          ),
        ),
    )
    for ((raw, expected) in validVectors) {
      val parsed = NuxBridgeWire.parseValueJson(raw)
      assertEquals(expected, parsed)
      val roundTripped = NuxBridgeWire.parseValueJson(NuxBridgeWire.encodeValueJson(parsed))
      assertEquals(expected, roundTripped)
    }

    val invalidVectors = listOf(
      """{"v":1}""",
      """{"t":"bytes","v":"AAAA"}""",
      """{"t":"number","v":true}""",
      """{"t":"duration_ms","v":true}""",
      """{"t":"moment_ms","v":false}""",
      """{"t":"bool","v":1}""",
      """{"t":"string","v":42}""",
      """{"t":"list","v":"not-a-list"}""",
      """{"t":"record","v":[]}""",
      nestedListJson(33),
      nestedListJson(65),
    )
    for (raw in invalidVectors) {
      assertBridgeErrorCode("invalidValue") { NuxBridgeWire.parseValueJson(raw) }
    }
  }

  @Test fun wireConformanceExternStoreOutcomesAndEventEnvelopes() {
    assertEquals(NuxExternResult.Ok(null), NuxBridgeWire.parseExternResultJson("""{"kind":"ok"}"""))
    assertEquals(
      NuxExternResult.Ok(NuxValue.StringValue("ready")),
      NuxBridgeWire.parseExternResultJson("""{"kind":"ok","value":{"t":"string","v":"ready"}}"""),
    )
    assertEquals(
      NuxExternResult.Fields(listOf(NuxValue.StringValue("alice"), NuxValue.Number(3.0))),
      NuxBridgeWire.parseExternResultJson("""{"kind":"fields","fields":[{"t":"string","v":"alice"},{"t":"number","v":3}]}"""),
    )
    for ((wire, expected) in listOf(
      "offline" to NuxFailureCode.OFFLINE,
      "timeout" to NuxFailureCode.TIMEOUT,
      "refused" to NuxFailureCode.REFUSED,
      "shape" to NuxFailureCode.SHAPE,
      "error" to NuxFailureCode.ERROR,
    )) {
      val parsed = NuxBridgeWire.parseExternResultJson(
        """{"kind":"failure","code":"$wire","reason":"r","message":"m"}""",
      ) as NuxExternResult.Failure
      assertEquals(expected, parsed.code)
    }

    assertEquals(
      NuxFailureCode.ERROR,
      (NuxBridgeWire.parseExternResultJson("""{"kind":"unexpected"}""") as NuxExternResult.Failure).code,
    )
    assertEquals(
      NuxFailureCode.SHAPE,
      (NuxBridgeWire.parseExternResultJson("""{"kind":"ok","value":{"t":"number","v":true}}""") as NuxExternResult.Failure).code,
    )
    assertEquals(
      NuxFailureCode.SHAPE,
      (NuxBridgeWire.parseExternResultJson("""{"kind":"fields"}""") as NuxExternResult.Failure).code,
    )

    for ((offerKind, expected) in listOf(
      "free_trial" to NuxStoreOfferKind.FREE_TRIAL,
      "pay_as_you_go" to NuxStoreOfferKind.PAY_AS_YOU_GO,
      "pay_up_front" to NuxStoreOfferKind.PAY_UP_FRONT,
    )) {
      val json = """{"found":true,"product":{"id":"pro","title":"Pro","price":"$9.99","period":"month","perMonth":"$9.99","owned":true,"offer":{"kind":"$offerKind","price":"$0.00","period":"day","units":7,"periods":1,"eligible":true}}}"""
      val product = NuxBridgeWire.parseStoreProductResponseJson(json).getOrThrow()!!
      assertEquals(expected, product.offer?.kind)
    }
    val minimal = NuxBridgeWire.parseStoreProductResponseJson(
      """{"found":true,"product":{"id":"lifetime_unlock","title":"Lifetime","price":"$99.99","period":"","owned":false}}""",
    ).getOrThrow()!!
    assertEquals("lifetime_unlock", minimal.id)
    assertNull(minimal.offer)
    assertNull(NuxBridgeWire.parseStoreProductResponseJson("""{"found":false}""").getOrThrow())

    assertTrue(NuxBridgeWire.parseStoreProductResponseJson("""{"errorCode":"offline","errorMessage":"Off"}""").exceptionOrNull() is NuxStoreError.Offline)
    assertTrue(NuxBridgeWire.parseStoreProductResponseJson("""{"errorCode":"timeout","errorMessage":"Timeout"}""").exceptionOrNull() is NuxStoreError.Timeout)
    assertTrue(NuxBridgeWire.parseStoreProductResponseJson("""{"errorCode":"other","errorMessage":"Err"}""").exceptionOrNull() is NuxStoreError.Other)

    assertEquals(true, NuxBridgeWire.parseStoreHasResponseJson("""{"owned":true}""").getOrThrow())
    assertEquals(false, NuxBridgeWire.parseStoreHasResponseJson("""{"owned":false}""").getOrThrow())
    assertTrue(NuxBridgeWire.parseStoreHasResponseJson("""{"errorCode":"offline","errorMessage":"Off"}""").exceptionOrNull() is NuxStoreError.Offline)
    assertTrue(NuxBridgeWire.parseStoreHasResponseJson("""{"errorCode":"timeout","errorMessage":"Timeout"}""").exceptionOrNull() is NuxStoreError.Timeout)
    assertTrue(NuxBridgeWire.parseStoreHasResponseJson("""{"errorCode":"other","errorMessage":"Err"}""").exceptionOrNull() is NuxStoreError.Other)

    assertEquals(NuxStorePurchaseStatus.COMPLETED, NuxBridgeWire.parseStorePurchaseStatus("completed"))
    assertEquals(NuxStorePurchaseStatus.CANCELED, NuxBridgeWire.parseStorePurchaseStatus("canceled"))
    assertEquals(NuxStorePurchaseStatus.FAILED, NuxBridgeWire.parseStorePurchaseStatus("failed"))
    assertEquals(NuxStorePurchaseStatus.PENDING, NuxBridgeWire.parseStorePurchaseStatus("pending"))
    assertEquals(NuxStorePurchaseStatus.FAILED, NuxBridgeWire.parseStorePurchaseStatus("cancelled"))
    assertEquals(NuxStorePurchaseStatus.FAILED, NuxBridgeWire.parseStorePurchaseStatus("deferred"))
    assertEquals(NuxStorePurchaseStatus.FAILED, NuxBridgeWire.parseStorePurchaseStatus(""))

    val sendEnvelope = JSONObject(
      NuxBridgeEvent.ExternCall(
        sessionId = "sess-1",
        requestId = "req-send-1",
        kind = "send",
        name = "track",
        args = mapOf("step" to NuxValue.Number(1.0), "screen" to NuxValue.StringValue("welcome")),
        library = "acme/analytics",
        awaited = false,
      ).toEnvelopeJson(),
    )
    assertTrue(sendEnvelope.getBoolean("standalone"))
    assertEquals("nuxExternCall", sendEnvelope.getString("name"))

    val restoreEnvelope = JSONObject(
      NuxBridgeEvent.StoreRestore(
        sessionId = "sess-1",
        requestId = "req-store-4",
        expiresAtMs = 1735689720000L,
      ).toEnvelopeJson(),
    )
    assertTrue(restoreEnvelope.getBoolean("standalone"))
    assertEquals("nuxStoreRequest", restoreEnvelope.getString("name"))
    assertEquals("restore", restoreEnvelope.getJSONObject("payload").getString("operation"))

    val failedEnvelope = JSONObject(
      NuxBridgeEvent.Outcome(
        sessionId = "sess-3",
        outcome = NuxOutcome.Failed(NuxError.SignatureInvalid("Detached Ed25519 signature verification failed.")),
      ).toEnvelopeJson(),
    )
    assertTrue(failedEnvelope.getBoolean("standalone"))
    assertEquals("nuxOutcome", failedEnvelope.getString("name"))
    assertEquals("failed", failedEnvelope.getJSONObject("payload").getString("kind"))
    assertEquals("invalidSignature", failedEnvelope.getJSONObject("payload").getString("errorCode"))

    val sizeEnvelope = JSONObject(
      NuxBridgeEvent.IntrinsicSize(sessionId = "sess-inline-1", width = 390.0, height = 420.0).toEnvelopeJson(),
    )
    assertTrue(sizeEnvelope.getBoolean("standalone"))
    assertEquals("nuxIntrinsicSize", sizeEnvelope.getString("name"))
  }

  @Test fun unrealAdapterRejectsMissingActivityInlineOnlyAndPresentTimeout() = runBlocking {
    val activity = Robolectric.buildActivity(Activity::class.java).create().get()

    val noActivityAdapter = UnrealNuxStandaloneBridge(
      applicationContext = activity.applicationContext,
      activityProvider = { null },
      emitMessage = { true },
    )
    assertBridgeErrorCode("noHostActivity") {
      noActivityAdapter.present("""{"sessionId":"s1","source":{"kind":"app_bundle","name":"intro.nux"}}""")
    }

    val adapter = UnrealNuxStandaloneBridge(
      applicationContext = activity.applicationContext,
      activityProvider = { activity },
      emitMessage = { true },
    )
    assertBridgeErrorCode("unsupportedOperation") {
      adapter.present("""{"sessionId":"s-inline","source":{"kind":"app_bundle","name":"intro.nux"},"presentationMode":"inline_only"}""")
    }

    adapter.dismiss("s-timeout", "present_timeout")
    assertBridgeErrorCode("operationTimeout") {
      adapter.present("""{"sessionId":"s-timeout","source":{"kind":"app_bundle","name":"intro.nux"}}""")
    }

    adapter.cancelAll("runtime_detached")
  }
}
