package ai.nuxie.unreal

import ai.nuxie.sdk.billing.RestoreResult
import ai.nuxie.sdk.features.FeatureAccess
import ai.nuxie.sdk.features.FeatureInfo
import ai.nuxie.sdk.features.SpendResult
import ai.nuxie.sdk.webfunnel.WebClaimRedemptionResult
import ai.nuxie.sdk.webfunnel.WebReturnMode
import ai.nuxie.sdk.webfunnel.WebSession
import ai.nuxie.sdk.webfunnel.WebSessionLifecycleStatus
import ai.nuxie.sdk.webfunnel.WebSessionStatus
import kotlinx.coroutines.runBlocking
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], manifest = Config.NONE)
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

  @Test fun webSurfaceSessionAndClaimWireMapsRetainAllFields() {
    val claim = WebClaimRedemptionResult(
      status = "redeemed",
      outcome = "merged",
      kind = "web_session_return",
      personId = "per_1",
      entitlements = mapOf("pro" to true),
      customerProperties = mapOf("tier" to "yearly", "steps" to 3),
      authoredExperienceId = "onboarding",
      returnRoute = "/done",
      returnParams = mapOf("plan" to "yearly"),
      returnMode = WebReturnMode.REPLACE,
      persistedState = mapOf("paid" to true, "note" to null),
      sessionId = "wss_123",
      cancelled = false,
    )
    val claimJson = toJsonObject(claim.toWire())
    assertEquals("web_session_return", claimJson.getString("kind"))
    assertEquals(true, claimJson.getBoolean("isWebSessionReturn"))
    assertEquals("onboarding", claimJson.getString("authoredExperienceId"))
    assertEquals("/done", claimJson.getString("returnRoute"))
    assertEquals("replace", claimJson.getString("returnMode"))
    assertEquals("wss_123", claimJson.getString("sessionId"))
    assertEquals(false, claimJson.getBoolean("cancelled"))
    assertTrue(claimJson.getJSONObject("persistedState").isNull("note"))

    val session = WebSession(
      sessionId = "wss_123",
      sessionUrl = "https://calm.nuxie.app/s/tok",
      expiresAtMillis = 1800000000000L,
      precreatedStripeSessionId = "cs_test_1",
    )
    val sessionJson = toJsonObject(session.toWire())
    assertEquals("wss_123", sessionJson.getString("sessionId"))
    assertEquals("https://calm.nuxie.app/s/tok", sessionJson.getString("sessionUrl"))
    assertEquals(1800000000000L, sessionJson.getLong("expiresAtMs"))
    assertEquals("cs_test_1", sessionJson.getString("precreatedStripeSessionId"))

    val status = WebSessionStatus(
      sessionId = "wss_123",
      status = WebSessionLifecycleStatus.COMPLETED,
      authoredExperienceId = "onboarding",
      targetRoute = "checkout",
      returnRoute = "/done",
      returnParams = mapOf("plan" to "yearly"),
      returnMode = WebReturnMode.GO,
      persistedState = mapOf("paid" to true),
      claimToken = "tok_9",
      completedAtMillis = 1799999000000L,
      expiresAtMillis = 1800000000000L,
    )
    val statusJson = toJsonObject(status.toWire())
    assertEquals("completed", statusJson.getString("status"))
    assertEquals("go", statusJson.getString("returnMode"))
    assertEquals("tok_9", statusJson.getString("claimToken"))
    assertEquals(1799999000000L, statusJson.getLong("completedAtMs"))
    assertEquals(1800000000000L, statusJson.getLong("expiresAtMs"))
  }
}
