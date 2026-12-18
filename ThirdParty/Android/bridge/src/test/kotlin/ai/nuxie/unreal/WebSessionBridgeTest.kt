package ai.nuxie.unreal

import ai.nuxie.sdk.webfunnel.WebFunnelException
import ai.nuxie.sdk.webfunnel.WebSession
import android.app.Activity
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], manifest = Config.NONE)
class WebSessionBridgeTest {
  @Test fun webFunnelExceptionEncodesStructuredFields() {
    val error = WebFunnelException(
      code = "claim_expired",
      message = "Claim expired",
      statusCode = 410,
      manageUrl = "https://calm.nuxie.app/manage",
      retryAfterMillis = 2500L,
      isRetryable = false,
    )
    val errJson = toJsonObject(error.toWire())
    assertTrue(errJson.getBoolean("isWebFunnelError"))
    assertEquals("claim_expired", errJson.getString("code"))
    assertEquals("Claim expired", errJson.getString("message"))
    assertEquals(410, errJson.getInt("statusCode"))
    assertEquals("https://calm.nuxie.app/manage", errJson.getString("manageUrl"))
    assertEquals(2500L, errJson.getLong("retryAfterMs"))
    assertFalse(errJson.getBoolean("isRetryable"))
  }

  @Test fun preparedWebSessionCacheConsumesOnce() {
    val activity = Robolectric.buildActivity(Activity::class.java).create().get()
    val runtime = NuxieUnrealRuntime(activity, object : NuxieUnrealRuntime.Callback {
      override fun onMessage(message: String): Boolean = true
    })
    val session = WebSession(
      sessionId = "wss_once",
      sessionUrl = "https://calm.nuxie.app/s/once",
      expiresAtMillis = 1900000000000L,
      precreatedStripeSessionId = "cs_once",
    )
    val wire = JSONObject(
      mapOf(
        "sessionId" to "wss_once",
        "sessionUrl" to "https://calm.nuxie.app/s/once",
        "expiresAtMs" to 1900000000000L,
        "precreatedStripeSessionId" to "cs_once",
      ),
    )
    runtime.cacheWebSession(session)
    assertEquals("wss_once", runtime.takeWebSession(wire).sessionId)

    var mismatchCode: String? = null
    try {
      runtime.takeWebSession(wire)
    } catch (error: WebFunnelException) {
      mismatchCode = error.code
    }
    assertEquals("web_session_identity_mismatch", mismatchCode)
  }
}
