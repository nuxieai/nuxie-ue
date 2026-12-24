package ai.nuxie.unreal

import ai.nuxie.sdk.*
import ai.nuxie.sdk.billing.PurchaseHandlingMode
import ai.nuxie.sdk.billing.RestoreResult
import ai.nuxie.sdk.features.FeatureAccess
import ai.nuxie.sdk.features.FeatureInfo
import ai.nuxie.sdk.features.SpendResult
import ai.nuxie.sdk.webfunnel.WebClaimRedemptionResult
import ai.nuxie.sdk.webfunnel.WebFunnelException
import ai.nuxie.sdk.webfunnel.WebSession
import ai.nuxie.sdk.webfunnel.WebSessionRequest
import ai.nuxie.sdk.webfunnel.WebSessionStatus
import kotlinx.coroutines.*
import org.json.JSONArray
import org.json.JSONObject
import java.lang.ref.WeakReference
import kotlin.math.floor

class NuxieUnrealRuntime(activity: android.app.Activity, private val callback: Callback) {
  interface Callback { fun onMessage(message: String): Boolean }
  private var activityReference = WeakReference(activity)
  private val context = activity.applicationContext
  companion object {
    const val NAME = "Nuxie"
    private var owner = WeakReference<NuxieUnrealRuntime>(null)
    private var configurationKey: String? = null
  }
  private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
  @Volatile private var session: String? = null
  private var snapshotJob: Job? = null
  private val cachedWebSessions = LinkedHashMap<String, WebSession>()
  private val purchases = NuxiePurchaseDelegateBridge(emitEvent = { name, value -> send(name, value) })
  private val standalone = UnrealNuxStandaloneBridge(
    applicationContext = context,
    activityProvider = { activityReference.get() },
    emitMessage = { message -> callback.onMessage(message) },
  )
  private val listener = object : NuxieListener {
    override fun onAppActionRequested(sdk: Nuxie, action: AppAction) {
      send("appAction", mapOf("name" to action.name,
        "payload" to action.payload?.mapValues { (_, v) -> v.toTaggedWire() },
        "experience" to mapOf("experienceId" to action.experience.experienceId,
          "experienceVersion" to action.experience.experienceVersion)))
    }
    override fun onWebClaimRedeemed(sdk: Nuxie, result: WebClaimRedemptionResult) {
      send("webClaimRedeemed", result.toWire())
    }
  }
  fun attachActivity(activity: android.app.Activity) { activityReference = WeakReference(activity) }
  fun invalidate() {
    scope.launch {
      snapshotJob?.cancel(); purchases.cancelPending("runtime_invalidated"); cachedWebSessions.clear(); standalone.cancelAll("runtime_invalidated")
      session = null
      if (owner.get() === this@NuxieUnrealRuntime) { owner.clear(); if (Nuxie.listener === listener) Nuxie.listener = null }
      scope.cancel()
    }
  }
  private class Promise(private val id: String, private val callback: Callback) {
    fun resolve(value: Any?) { callback.onMessage(JSONObject(mapOf("requestId" to id, "result" to (value ?: JSONObject.NULL))).toString()) }
    fun reject(code: String, message: String?, error: Exception) {
      val payload = if (error is WebFunnelException) {
        error.toWire().toMutableMap().apply {
          this["code"] = code
          if (message != null) this["message"] = message
        }
      } else {
        mutableMapOf<String, Any?>("code" to code, "message" to (message ?: "Native operation failed"))
      }
      callback.onMessage(toJsonObject(mapOf("requestId" to id, "error" to payload)).toString())
    }
  }
  fun dispatch(json: String) {
    val request = JSONObject(json)
    val promise = Promise(request.getString("requestId"), callback)
    try {
      val a = request.getJSONObject("arguments")
      val s = a.optString("session")
      when(request.getString("method")) {
        "nuxPreload" -> runStandalone(promise) { standalone.preload(a.getString("sourceJson")); null }
        "nuxPresent" -> runStandalone(promise) { standalone.present(a.getString("startPayloadJson")); null }
        "nuxUpdateResources" -> runStandalone(promise) { standalone.updateResources(a.getString("sessionId"), a.getString("resourcesJson")); null }
        "nuxSetColorScheme" -> runStandalone(promise) { standalone.setColorScheme(a.getString("sessionId"), a.getString("colorScheme")); null }
        "nuxUpdateHandlers" -> runStandalone(promise) { standalone.updateHandlers(a.getString("sessionId"), a.getString("handlersJson")); null }
        "nuxDismiss" -> runStandalone(promise) { standalone.dismiss(a.getString("sessionId"), a.optString("reason", "").takeIf { it.isNotEmpty() }); null }
        "nuxDetach" -> runStandalone(promise) { standalone.cancelAll("runtime_detached"); null }
        "completeNuxExternCall" -> runStandalone(promise) { standalone.completeExternCall(a.getString("requestId"), a.getString("resultJson")); null }
        "completeNuxStoreProduct" -> runStandalone(promise) { standalone.completeStoreProduct(a.getString("requestId"), a.getString("responseJson")); null }
        "completeNuxStoreHas" -> runStandalone(promise) { standalone.completeStoreHas(a.getString("requestId"), a.getString("responseJson")); null }
        "completeNuxStoreStatus" -> runStandalone(promise) { standalone.completeStoreStatus(a.getString("requestId"), a.getString("status")); null }
        "configure" -> configure(a.getString("configuration"), promise)
        "shutdown" -> shutdown(s, promise)
        "identify" -> identify(s, a.getString("customerId"), a.getString("properties"), promise)
        "reset" -> reset(s, promise)
        "getIdentity" -> getIdentity(s, promise)
        "trigger" -> trigger(s, a.getString("event"), a.getString("properties"), promise)
        "dismiss" -> dismiss(s, promise)
        "navigate" -> navigate(s, a.getString("url"), promise)
        "canHandleWebClaimUrl" -> canHandleWebClaimUrl(a.getString("url"), a.getString("options"), promise)
        "handleDeepLink" -> handleDeepLink(s, a.getString("url"), a.getString("options"), promise)
        "handleIntent" -> handleIntent(s, a.getString("options"), promise)
        "redeemWebClaimUrl" -> redeemWebClaimUrl(s, a.getString("url"), a.getString("options"), promise)
        "redeemWebClaimToken" -> redeemWebClaimToken(s, a.getString("token"), promise)
        "prepareWebSession" -> prepareWebSession(s, a.getString("request"), promise)
        "openWebSession" -> openWebSession(s, a.getString("request"), promise)
        "openPreparedWebSession" -> openPreparedWebSession(s, a.getString("webSession"), promise)
        "getWebSessionStatus" -> getWebSessionStatus(s, a.getString("sessionId"), promise)
        "reconcilePendingWebSession" -> reconcilePendingWebSession(s, promise)
        "hasFeature" -> hasFeature(s, a.getString("featureId"), a.getString("options"), promise)
        "spendFeature" -> spendFeature(s, a.getString("featureId"), a.getString("options"), promise)
        "refreshFeatures" -> refreshFeatures(s, promise)
        "completePurchase" -> completePurchase(s, a.getString("requestId"), a.getString("result"), promise)
        "completeRestore" -> completeRestore(s, a.getString("requestId"), a.getString("result"), promise)
        else -> throw BridgeFailure("invalidMethod", "Unknown bridge method")
      }
    } catch (e: Exception) { promise.reject("invalidArgument", e.message, e) }
  }
  private fun send(name: String, payload: Map<String, Any?>): Boolean {
    val attached = session ?: return false
    // Capture provenance on the native callback thread, before any game-thread dispatch.
    val generation = Nuxie.features.snapshot.value.identityGeneration.toString()
    return callback.onMessage(toJsonObject(mapOf("session" to attached, "identityGeneration" to generation,
      "name" to name, "payload" to payload)).toString())
  }
  private fun runStandalone(promise: Promise, block: suspend () -> Any?) {
    scope.launch {
      try {
        promise.resolve(block())
      } catch (error: Exception) {
        val (code, message) = UnrealNuxStandaloneBridge.errorCodeAndMessage(error)
        promise.reject(code, message, error)
      }
    }
  }
  private fun run(promise: Promise, attached: String? = null, block: suspend () -> Any?) {
    scope.launch {
      try {
        if (attached != null && (attached != session || owner.get() !== this@NuxieUnrealRuntime)) throw BridgeFailure("sessionExpired", "Configure Nuxie in this runtime first")
        promise.resolve(block())
      } catch (error: WebFunnelException) {
        promise.reject(error.code, error.message, error)
      } catch (error: Exception) { promise.reject((error as? BridgeFailure)?.code ?: "nativeError", error.message, error) }
    }
  }
  private fun configure(configuration: String, promise: Promise) = run(promise) {
    if (!android.os.Build.SUPPORTED_ABIS.any { it == "arm64-v8a" || it == "x86_64" }) throw BridgeFailure("unsupportedArchitecture", "Nuxie requires a 64-bit Android device")
    val input = JSONObject(configuration)
    if (input.getInt("contract") != 1) throw BridgeFailure("incompatibleBridge", "Rebuild the app with the matching native SDK")
    val attached = input.getString("session")
    val apiKey = input.getString("apiKey")
    require(apiKey.isNotBlank() && attached.isNotBlank())
    input.remove("session")
    val key = JSONObject(input.toMap().toSortedMap()).toString()
    if (owner.get() != null && owner.get() !== this) throw BridgeFailure("engineAlreadyAttached", "Another runtime owns Nuxie")
    if (configurationKey != null && configurationKey != key) throw BridgeFailure("alreadyConfigured", "Shutdown before changing configuration")
    if (Nuxie.isSetup && configurationKey == null) throw BridgeFailure("alreadyConfigured", "Nuxie was configured outside Unreal")
    owner = WeakReference(this); session = attached
    purchases.cancelPending("session_replaced"); snapshotJob?.cancel(); cachedWebSessions.clear()
    try {
      val activity = activityReference.get()?.takeUnless { it.isDestroyed }
        ?: throw BridgeFailure("missingActivity", "The Unreal Activity is no longer available")
      val config = NuxieConfiguration(apiKey = apiKey).apply {
        environment = if (input.optString("environment") == "development") NuxieEnvironment.DEVELOPMENT else NuxieEnvironment.PRODUCTION
        logLevel = when(input.optString("logLevel")) {
          "verbose" -> LogLevel.VERBOSE; "debug" -> LogLevel.DEBUG; "info" -> LogLevel.INFO
          "error" -> LogLevel.ERROR; "none" -> LogLevel.NONE; else -> LogLevel.WARN
        }
        experiencesEnabled = input.optBoolean("experiencesEnabled", true)
        purchaseHandlingMode = if (input.optString("purchaseHandlingMode") == "observer") PurchaseHandlingMode.APP_MANAGED else PurchaseHandlingMode.NUXIE_MANAGED
        purchaseDelegate = if (input.optBoolean("externalBilling")) purchases else null
      }
      if ((context.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
        activity.intent?.getStringExtra("NUXIE_UNREAL_API_ENDPOINT")?.let {
          config.testingOverrides.apiEndpoint = java.net.URL(it)
        }
      }
      Nuxie.listener = listener
      if (Nuxie.isSetup) Nuxie.setPurchaseDelegate(config.purchaseDelegate)
      else Nuxie.setup(activity, config)
      configurationKey = key
      snapshotJob = scope.launch { Nuxie.features.snapshot.collect { send("features", it.toWire()) } }
      JSONObject(mapOf("session" to attached, "contract" to 1, "nativeVersion" to Nuxie.version,
        "snapshot" to Nuxie.features.snapshot.value.toWire(), "identity" to identityWire())).toString()
    } catch (error: Exception) {
      if (!Nuxie.isSetup) { owner.clear(); session = null; if (Nuxie.listener === listener) Nuxie.listener = null }
      throw error
    }
  }
  private fun shutdown(session: String, promise: Promise) = run(promise, session) {
    snapshotJob?.cancel(); purchases.cancelPending("shutdown"); cachedWebSessions.clear()
    withContext(Dispatchers.Default) { Nuxie.shutdownAndAwait() }
    if (Nuxie.listener === listener) Nuxie.listener = null
    this.session = null; owner.clear(); configurationKey = null; null
  }
  private fun identify(session: String, customerId: String, properties: String, promise: Promise) = run(promise, session) {
    cachedWebSessions.clear()
    val options = JSONObject(properties)
    Nuxie.identify(customerId, options.optJSONObject("properties")?.toMap(), options.optJSONObject("propertiesSetOnce")?.toMap()); JSONObject(mapOf("snapshot" to Nuxie.features.snapshot.value.toWire(), "identity" to identityWire())).toString()
  }
  private fun reset(session: String, promise: Promise) = run(promise, session) {
    cachedWebSessions.clear()
    Nuxie.reset()
    JSONObject(mapOf("snapshot" to Nuxie.features.snapshot.value.toWire(), "identity" to identityWire())).toString()
  }
  private fun getIdentity(session: String, promise: Promise) = run(promise, session) {
    JSONObject(mapOf("distinctId" to Nuxie.distinctId, "anonymousId" to Nuxie.anonymousId, "isIdentified" to Nuxie.isIdentified)).toString()
  }
  private fun trigger(session: String, event: String, properties: String, promise: Promise) = run(promise, session) { Nuxie.trigger(event, JSONObject(properties).toMap()); null }
  private fun dismiss(session: String, promise: Promise) = run(promise, session) { Nuxie.dismiss(); null }
  private fun navigate(session: String, url: String, promise: Promise) = run(promise, session) {
    if (url.isBlank()) throw BridgeFailure("invalidArgument", "Missing or empty url")
    JSONObject(mapOf("handled" to Nuxie.navigate(url))).toString()
  }
  private fun canHandleWebClaimUrl(url: String, options: String, promise: Promise) = run(promise) {
    val param = JSONObject(options).nullableString("claimQueryParameter")
    JSONObject(mapOf("canHandle" to Nuxie.canHandleWebClaimUrl(url, param))).toString()
  }
  private suspend fun <T> withWebClaimFailureReporting(attached: String, block: suspend () -> T): T {
    val expectedGeneration = Nuxie.features.snapshot.value.identityGeneration
    return try {
      block()
    } catch (error: WebFunnelException) {
      if (attached == session &&
          owner.get() === this@NuxieUnrealRuntime &&
          Nuxie.features.snapshot.value.identityGeneration == expectedGeneration) {
        send("webClaimFailed", error.toWire())
      }
      throw error
    }
  }
  private fun handleDeepLink(session: String, url: String, options: String, promise: Promise) = run(promise, session) {
    val param = JSONObject(options).nullableString("claimQueryParameter")
    val result = withWebClaimFailureReporting(session) { Nuxie.handleDeepLink(url, param) }
    val claim = (result as? NuxieDeepLinkResult.WebClaim)?.result
    toJsonObject(mapOf("result" to claim?.toWire())).toString()
  }
  private fun handleIntent(session: String, options: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    val param = JSONObject(options).nullableString("claimQueryParameter")
    val result = withWebClaimFailureReporting(session) { Nuxie.handleIntent(activity.intent, param) }
    val claim = (result as? NuxieDeepLinkResult.WebClaim)?.result
    toJsonObject(mapOf("result" to claim?.toWire())).toString()
  }
  private fun redeemWebClaimUrl(session: String, url: String, options: String, promise: Promise) = run(promise, session) {
    val param = JSONObject(options).nullableString("claimQueryParameter")
    val result = withWebClaimFailureReporting(session) { Nuxie.redeemWebClaim(android.net.Uri.parse(url), param) }
      ?: throw WebFunnelException(
        code = "invalid_url",
        message = "URL does not carry a valid web claim token.",
        isRetryable = false,
      )
    toJsonObject(result.toWire()).toString()
  }
  private fun redeemWebClaimToken(session: String, token: String, promise: Promise) = run(promise, session) {
    toJsonObject(withWebClaimFailureReporting(session) { Nuxie.redeemWebClaim(token) }.toWire()).toString()
  }
  private fun prepareWebSession(session: String, request: String, promise: Promise) = run(promise, session) {
    val prepared = Nuxie.prepareWebSession(parseWebSessionRequest(JSONObject(request)))
    cacheWebSession(prepared)
    toJsonObject(prepared.toWire()).toString()
  }
  private fun openWebSession(session: String, request: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    val opened = Nuxie.openWebSession(activity, parseWebSessionRequest(JSONObject(request)))
    evictWebSession(opened.sessionId)
    toJsonObject(opened.toWire()).toString()
  }
  private fun openPreparedWebSession(session: String, webSession: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    val startGeneration = Nuxie.features.snapshot.value.identityGeneration
    val resolved = takeWebSession(JSONObject(webSession))
    try {
      Nuxie.openWebSession(activity, resolved)
    } catch (error: WebFunnelException) {
      if (error.isRetryable &&
          session == this.session &&
          owner.get() === this@NuxieUnrealRuntime &&
          Nuxie.features.snapshot.value.identityGeneration == startGeneration) {
        cacheWebSession(resolved)
      }
      throw error
    }
    null
  }
  private fun getWebSessionStatus(session: String, sessionId: String, promise: Promise) = run(promise, session) {
    if (sessionId.isBlank()) throw BridgeFailure("invalidArgument", "Missing or empty sessionId")
    toJsonObject(Nuxie.getWebSessionStatus(sessionId).toWire()).toString()
  }
  private fun reconcilePendingWebSession(session: String, promise: Promise) = run(promise, session) {
    Nuxie.reconcilePendingWebSession()
    null
  }
  private fun requireLiveActivity(): android.app.Activity {
    val activity = activityReference.get()
    if (activity == null || activity.isFinishing || activity.isDestroyed) {
      throw BridgeFailure("missingActivity", "A foreground Activity is required for this Web Funnel operation")
    }
    return activity
  }
  internal fun cacheWebSession(session: WebSession) {
    cachedWebSessions.remove(session.sessionId)
    cachedWebSessions[session.sessionId] = session
    while (cachedWebSessions.size > 64) {
      val oldest = cachedWebSessions.keys.firstOrNull() ?: break
      cachedWebSessions.remove(oldest)
    }
  }
  internal fun evictWebSession(sessionId: String) {
    cachedWebSessions.remove(sessionId)
  }
  internal fun takeWebSession(input: JSONObject): WebSession {
    val sessionId = input.nullableString("sessionId")?.trim()?.takeIf { it.isNotEmpty() }
      ?: throw BridgeFailure("invalidArgument", "Missing sessionId")
    val sessionUrl = input.nullableString("sessionUrl")?.trim()?.takeIf { it.isNotEmpty() }
      ?: throw BridgeFailure("invalidArgument", "Missing sessionUrl")
    if (!input.has("expiresAtMs") || input.isNull("expiresAtMs")) throw BridgeFailure("invalidArgument", "Missing expiresAtMs")
    val rawExpires = input.get("expiresAtMs")
    if (rawExpires !is Number) throw BridgeFailure("invalidArgument", "Expected integer expiresAtMs")
    val expiresAtMs = rawExpires.toLong()
    val precreatedStripeSessionId = input.nullableString("precreatedStripeSessionId")?.trim()?.takeIf { it.isNotEmpty() }
    val cached = cachedWebSessions[sessionId]
    if (cached != null &&
      cached.sessionUrl == sessionUrl &&
      cached.expiresAtMillis == expiresAtMs &&
      cached.precreatedStripeSessionId == precreatedStripeSessionId
    ) {
      evictWebSession(sessionId)
      return cached
    }
    throw WebFunnelException(
      code = "web_session_identity_mismatch",
      message = "Web session is no longer active or belongs to a different account; prepare a fresh session.",
      isRetryable = false,
    )
  }
  private fun hasFeature(session: String, featureId: String, options: String, promise: Promise) = run(promise, session) {
    val input = JSONObject(options)
    val requiredBalance = input.positiveInt("requiredBalance", 1)
    val refresh = input.optBoolean("refresh", false)
    val result = Nuxie.hasFeature(featureId, requiredBalance, refresh)
    JSONObject(result.toWire()).toString()
  }
  private fun spendFeature(session: String, featureId: String, options: String, promise: Promise) = run(promise, session) {
    val input = JSONObject(options)
    val amount = input.positiveInt("amount", 1)
    val operation = input.optString("operation").takeIf { it.isNotBlank() }
      ?: throw BridgeFailure("invalidArgument", "Missing or empty operation")
    val result = Nuxie.spendFeature(featureId, amount, operation)
    JSONObject(result.toWire()).toString()
  }
  private fun refreshFeatures(session: String, promise: Promise) = run(promise, session) {
    val features = Nuxie.refreshFeatures()
    JSONObject(mapOf("all" to features.mapValues { it.value.toWire() })).toString()
  }
  private fun completePurchase(session: String, requestId: String, result: String, promise: Promise) = run(promise, session) { purchases.completePurchase(requestId, JSONObject(result).toMap()); null }
  private fun completeRestore(session: String, requestId: String, result: String, promise: Promise) = run(promise, session) { purchases.completeRestore(requestId, JSONObject(result).toMap()); null }
}
internal class BridgeFailure(val code: String, message: String) : IllegalStateException(message)
internal fun FeatureAccess.toWire(): Map<String, Any?> = mapOf(
  "featureId" to featureId,
  "allowed" to allowed,
  "isMetered" to isMetered,
  "unlimited" to unlimited,
  "balance" to balance,
  "endsAtMs" to endsAtMillis,
  "staleAtMs" to staleAtMillis,
)
internal fun SpendResult.toWire(): Map<String, Any?> = mapOf(
  "featureId" to featureId,
  "operation" to operation,
  "amount" to amount,
  "spent" to spent,
  "reason" to reason,
  "balance" to balance,
  "unlimited" to unlimited,
)
internal fun FeatureInfo.Snapshot.toWire(): Map<String, Any?> = mapOf("identityGeneration" to identityGeneration.toString(), "revision" to revision.toString(),
  "state" to when(state) { FeatureInfo.State.Unknown -> "unknown"; FeatureInfo.State.Ready -> "ready"; FeatureInfo.State.Reconciling -> "reconciling" },
  "all" to all.mapValues { it.value.toWire() })
private fun JSONObject.positiveInt(key: String, default: Int): Int {
  if (!has(key) || isNull(key)) return default
  val raw = get(key)
  if (raw !is Number) throw BridgeFailure("invalidArgument", "Expected integer $key")
  val value = raw.toDouble()
  if (!value.isFinite() || value != floor(value) || value < 1.0 || value > Int.MAX_VALUE.toDouble()) {
    throw BridgeFailure("invalidArgument", "Expected positive 32-bit integer $key")
  }
  return value.toInt()
}
private fun JSONObject.toMap(): Map<String, Any?> = keys().asSequence().associateWith { key -> jsonValue(get(key)) }
private fun jsonValue(value: Any?): Any? = when(value) {
  JSONObject.NULL -> null
  is JSONObject -> value.toMap()
  is JSONArray -> (0 until value.length()).map { jsonValue(value.get(it)) }
  else -> value
}

private fun identityWire() = mapOf("distinctId" to Nuxie.distinctId, "anonymousId" to Nuxie.anonymousId, "isIdentified" to Nuxie.isIdentified)
private fun JSONObject.nullableString(key: String): String? = if (!has(key) || isNull(key)) null else getString(key)
private fun AppActionValue.toTaggedWire(): Map<String, Any> = when(this) {
  is AppActionValue.String -> mapOf("kind" to "string", "value" to value)
  is AppActionValue.Int -> mapOf("kind" to "integer", "value" to value.toString())
  is AppActionValue.Double -> mapOf("kind" to "number", "value" to value)
  is AppActionValue.Bool -> mapOf("kind" to "boolean", "value" to value)
}
internal fun toJsonObject(map: Map<String, Any?>): JSONObject {
  val obj = JSONObject()
  for ((k, v) in map) obj.put(k, toJsonValue(v))
  return obj
}
private fun toJsonValue(value: Any?): Any = when (value) {
  null -> JSONObject.NULL
  is JSONObject -> value
  is JSONArray -> value
  is Map<*, *> -> {
    val obj = JSONObject()
    for ((k, v) in value) {
      if (k is String) obj.put(k, toJsonValue(v))
    }
    obj
  }
  is Iterable<*> -> {
    val arr = JSONArray()
    for (item in value) arr.put(toJsonValue(item))
    arr
  }
  else -> value
}
private fun JSONObject.toStringMap(field: String): Map<String, String> {
  val out = LinkedHashMap<String, String>()
  val keys = keys()
  while (keys.hasNext()) {
    val key = keys.next()
    val raw = get(key)
    if (raw !is String) throw BridgeFailure("invalidArgument", "$field.$key must be a string")
    out[key] = raw
  }
  return out
}
private fun validatePersistedState(value: Any?, depth: Int = 0) {
  if (depth > 32) throw BridgeFailure("invalidArgument", "persistedState exceeds maximum nesting depth of 32")
  when (value) {
    null, is String, is Boolean, is Int, is Long -> Unit
    is Number -> if (!value.toDouble().isFinite()) throw BridgeFailure("invalidArgument", "persistedState contains a non-finite number")
    is List<*> -> value.forEach { validatePersistedState(it, depth + 1) }
    is Map<*, *> -> value.values.forEach { validatePersistedState(it, depth + 1) }
    else -> throw BridgeFailure("invalidArgument", "Unsupported JSON value in persistedState")
  }
}
internal fun WebFunnelException.toWire(): Map<String, Any?> = buildMap {
  put("isWebFunnelError", true)
  put("code", code)
  put("message", message)
  put("isRetryable", isRetryable)
  statusCode?.let { put("statusCode", it) }
  manageUrl?.let { put("manageUrl", it) }
  retryAfterMillis?.let { put("retryAfterMs", it) }
}
internal fun WebClaimRedemptionResult.toWire(): Map<String, Any?> = mapOf(
  "status" to status,
  "outcome" to outcome,
  "kind" to kind,
  "isWebSessionReturn" to isWebSessionReturn,
  "personId" to personId,
  "verifiedEmail" to verifiedEmail,
  "stripeCustomerId" to stripeCustomerId,
  "entitlements" to entitlements,
  "features" to features.mapValues { (_, access) ->
    mapOf("active" to access.active, "unlimited" to access.unlimited, "balance" to access.balance, "endsAtMs" to access.endsAtMillis)
  },
  "customerProperties" to customerProperties,
  "webContext" to webContext?.let { ctx ->
    mapOf(
      "experienceId" to ctx.experienceId,
      "productId" to ctx.productId,
      "returnScreen" to ctx.returnScreen,
      "quizAnswers" to ctx.quizAnswers.mapValues { (_, v) -> v.toTaggedWire() },
      "attribution" to ctx.attribution,
      "values" to ctx.values.mapValues { (_, v) -> v.toTaggedWire() },
    )
  },
  "authoredExperienceId" to authoredExperienceId,
  "returnRoute" to returnRoute,
  "returnParams" to returnParams,
  "returnMode" to returnMode?.wireValue,
  "persistedState" to persistedState,
  "sessionId" to sessionId,
  "cancelled" to cancelled,
)
internal fun WebSession.toWire(): Map<String, Any?> = mapOf(
  "sessionId" to sessionId,
  "sessionUrl" to sessionUrl,
  "expiresAtMs" to expiresAtMillis,
  "precreatedStripeSessionId" to precreatedStripeSessionId,
)
internal fun WebSessionStatus.toWire(): Map<String, Any?> = mapOf(
  "sessionId" to sessionId,
  "status" to status.wireValue,
  "authoredExperienceId" to authoredExperienceId,
  "targetRoute" to targetRoute,
  "returnRoute" to returnRoute,
  "returnParams" to returnParams,
  "returnMode" to returnMode?.wireValue,
  "persistedState" to persistedState,
  "claimToken" to claimToken,
  "completedAtMs" to completedAtMillis,
  "expiresAtMs" to expiresAtMillis,
)
private fun parseWebSessionRequest(input: JSONObject): WebSessionRequest {
  val targetParams = if (input.has("targetParams") && !input.isNull("targetParams")) {
    val obj = input.optJSONObject("targetParams") ?: throw BridgeFailure("invalidArgument", "targetParams must be an object")
    obj.toStringMap("targetParams")
  } else null
  val persistedState = if (input.has("persistedState") && !input.isNull("persistedState")) {
    val obj = input.optJSONObject("persistedState") ?: throw BridgeFailure("invalidArgument", "persistedState must be an object")
    obj.toMap().also { validatePersistedState(it, 1) }
  } else null
  return WebSessionRequest(
    authoredExperienceId = input.nullableString("authoredExperienceId")?.trim()?.takeIf { it.isNotEmpty() },
    experienceId = input.nullableString("experienceId")?.trim()?.takeIf { it.isNotEmpty() },
    experienceVersionId = input.nullableString("experienceVersionId")?.trim()?.takeIf { it.isNotEmpty() },
    targetRoute = input.nullableString("targetRoute")?.trim()?.takeIf { it.isNotEmpty() },
    targetParams = targetParams,
    targetQuery = input.nullableString("targetQuery")?.trim()?.takeIf { it.isNotEmpty() },
    persistedState = persistedState,
    productId = input.nullableString("productId")?.trim()?.takeIf { it.isNotEmpty() },
    locale = input.nullableString("locale")?.trim()?.takeIf { it.isNotEmpty() },
    customerEmail = input.nullableString("customerEmail")?.trim()?.takeIf { it.isNotEmpty() },
  )
}
