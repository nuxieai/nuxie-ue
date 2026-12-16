package ai.nuxie.unreal

import ai.nuxie.sdk.billing.RestoreResult
import ai.nuxie.sdk.features.FeatureAccess
import ai.nuxie.sdk.features.FeatureInfo
import ai.nuxie.sdk.features.SpendResult
import kotlinx.coroutines.runBlocking
import org.junit.Assert.*
import org.junit.Test

class BridgeContractsTest {
  @Test fun missingControllerReplyTimesOut() = runBlocking {
    val bridge = NuxiePurchaseDelegateBridge({ _, _ -> true }, timeoutMs = 10)
    assertTrue(bridge.restorePurchases() is RestoreResult.Failed)
  }

  @Test fun completionUsesMatchingIdAndSettlesOnlyOnce() = runBlocking {
    lateinit var bridge: NuxiePurchaseDelegateBridge
    bridge = NuxiePurchaseDelegateBridge({ name, payload ->
      assertEquals("restore", name)
      val id = payload["requestId"] as String
      bridge.completeRestore("wrong-id", mapOf("type" to "failed"))
      bridge.completeRestore(id, mapOf("type" to "restored"))
      bridge.completeRestore(id, mapOf("type" to "failed"))
      true
    })
    assertEquals(RestoreResult.Restored, bridge.restorePurchases())
  }

  @Test fun shutdownSettlesOutstandingControllerRequests() = runBlocking {
    lateinit var bridge: NuxiePurchaseDelegateBridge
    bridge = NuxiePurchaseDelegateBridge({ _, _ -> bridge.cancelPending("shutdown"); true })
    assertTrue(bridge.restorePurchases() is RestoreResult.Failed)
  }

  @Test fun syncFeatureAccessAndSpendResultWireMapsRetainAllFields() {
    val access = FeatureAccess(
      featureId = "credits",
      allowed = true,
      isMetered = true,
      unlimited = false,
      balance = 12,
      endsAtMillis = 1700000000000L,
      staleAtMillis = null,
    )
    val accessWire = access.toWire()
    assertEquals("credits", accessWire["featureId"])
    assertEquals(true, accessWire["allowed"])
    assertEquals(true, accessWire["isMetered"])
    assertEquals(false, accessWire["unlimited"])
    assertEquals(12, accessWire["balance"])
    assertEquals(1700000000000L, accessWire["endsAtMs"])
    assertTrue(accessWire.containsKey("staleAtMs"))
    assertNull(accessWire["staleAtMs"])

    val spend = SpendResult(
      featureId = "credits",
      operation = "op-1",
      amount = 3,
      spent = false,
      reason = "not_enough",
      balance = 2,
      unlimited = false,
    )
    val spendWire = spend.toWire()
    assertEquals("credits", spendWire["featureId"])
    assertEquals("op-1", spendWire["operation"])
    assertEquals(3, spendWire["amount"])
    assertEquals(false, spendWire["spent"])
    assertEquals("not_enough", spendWire["reason"])
    assertEquals(2, spendWire["balance"])
    assertEquals(false, spendWire["unlimited"])

    val snapshot = FeatureInfo.Snapshot(
      all = mapOf("credits" to access),
      state = FeatureInfo.State.Ready,
      identityGeneration = 4L,
      revision = 9L,
    )
    val snapshotWire = snapshot.toWire()
    assertEquals("4", snapshotWire["identityGeneration"])
    assertEquals("9", snapshotWire["revision"])
    assertEquals("ready", snapshotWire["state"])
  }
}
