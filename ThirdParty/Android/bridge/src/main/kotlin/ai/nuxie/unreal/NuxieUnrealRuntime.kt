package ai.nuxie.unreal

import ai.nuxie.sdk.*
import ai.nuxie.sdk.billing.PurchaseHandlingMode
import ai.nuxie.sdk.billing.RestoreResult
import ai.nuxie.sdk.features.FeatureAccess
import ai.nuxie.sdk.features.FeatureInfo
import ai.nuxie.sdk.features.SpendResult
import ai.nuxie.sdk.webfunnel.WebBreakoutRequest
import ai.nuxie.sdk.webfunnel.WebBreakoutSession
import ai.nuxie.sdk.webfunnel.WebClaimRedemptionResult
import ai.nuxie.sdk.webfunnel.WebFunnelException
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
  private val cachedBreakoutSessions = LinkedHashMap<String, WebBreakoutSession>()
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
      snapshotJob?.cancel(); purchases.cancelPending("runtime_invalidated"); cachedBreakoutSessions.clear(); standalone.cancelAll("runtime_invalidated")
      session = null
      if (owner.get() === this@NuxieUnrealRuntime) { owner.clear(); if (Nuxie.listener === listener) Nuxie.listener = null }
      scope.cancel()
    }
  }
  private class Promise(private val id: String, private val callback: Callback) {
    fun resolve(value: Any?) { callback.onMessage(JSONObject(mapOf("requestId" to id, "result" to (value ?: JSONObject.NULL))).toString()) }
    fun reject(code: String, message: String?, error: Exception) {
      val payload = mutableMapOf<String, Any?>("code" to code, "message" to (message ?: "Native operation failed"))
      if (error is WebFunnelException) {
        payload["isWebFunnelError"] = true
        payload["isRetryable"] = error.isRetryable
        error.statusCode?.let { payload["statusCode"] = it }
        error.manageUrl?.let { payload["manageUrl"] = it }
        error.retryAfterMillis?.let { payload["retryAfterMs"] = it }
      }
      callback.onMessage(JSONObject(mapOf("requestId" to id, "error" to payload)).toString())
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
        "redeemWebClaim" -> redeemWebClaim(s, a.getString("token"), promise)
        "prepareWebBreakout" -> prepareWebBreakout(s, a.getString("request"), promise)
        "openWebBreakout" -> openWebBreakout(s, a.getString("breakoutSession"), promise)
        "startWebBreakout" -> startWebBreakout(s, a.getString("request"), promise)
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
    return callback.onMessage(JSONObject(mapOf("session" to attached, "identityGeneration" to generation,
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
    purchases.cancelPending("session_replaced"); snapshotJob?.cancel(); cachedBreakoutSessions.clear()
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
        webCheckoutRouting = if (input.optString("webCheckoutRouting") == "prefer_web_breakout") {
          WebCheckoutRouting.PREFER_WEB_BREAKOUT
        } else {
          WebCheckoutRouting.EXPERIENCE_CONTROLLED
        }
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
    snapshotJob?.cancel(); purchases.cancelPending("shutdown"); cachedBreakoutSessions.clear()
    withContext(Dispatchers.Default) { Nuxie.shutdownAndAwait() }
    if (Nuxie.listener === listener) Nuxie.listener = null
    this.session = null; owner.clear(); configurationKey = null; null
  }
  private fun identify(session: String, customerId: String, properties: String, promise: Promise) = run(promise, session) {
    cachedBreakoutSessions.clear()
    val options = JSONObject(properties)
    Nuxie.identify(customerId, options.optJSONObject("properties")?.toMap(), options.optJSONObject("propertiesSetOnce")?.toMap()); JSONObject(mapOf("snapshot" to Nuxie.features.snapshot.value.toWire(), "identity" to identityWire())).toString()
  }
  private fun reset(session: String, promise: Promise) = run(promise, session) {
    cachedBreakoutSessions.clear()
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
  private fun handleDeepLink(session: String, url: String, options: String, promise: Promise) = run(promise, session) {
    val param = JSONObject(options).nullableString("claimQueryParameter")
    val result = Nuxie.handleDeepLink(url, param)
    JSONObject(mapOf("result" to result?.toWire())).toString()
  }
  private fun handleIntent(session: String, options: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    val param = JSONObject(options).nullableString("claimQueryParameter")
    val result = Nuxie.handleIntent(activity.intent, param)
    JSONObject(mapOf("result" to result?.toWire())).toString()
  }
  private fun redeemWebClaim(session: String, token: String, promise: Promise) = run(promise, session) {
    JSONObject(Nuxie.redeemWebClaim(token).toWire()).toString()
  }
  private fun prepareWebBreakout(session: String, request: String, promise: Promise) = run(promise, session) {
    val prepared = Nuxie.prepareWebBreakout(parseBreakoutRequest(JSONObject(request)))
    cacheBreakoutSession(prepared)
    JSONObject(prepared.toWire()).toString()
  }
  private fun openWebBreakout(session: String, breakoutSession: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    Nuxie.openWebBreakout(activity, resolveBreakoutSession(JSONObject(breakoutSession)))
    null
  }
  private fun startWebBreakout(session: String, request: String, promise: Promise) = run(promise, session) {
    val activity = requireLiveActivity()
    val started = Nuxie.startWebBreakout(activity, parseBreakoutRequest(JSONObject(request)))
    cacheBreakoutSession(started)
    JSONObject(started.toWire()).toString()
  }
  private fun requireLiveActivity(): android.app.Activity {
    val activity = activityReference.get()
    if (activity == null || activity.isFinishing || activity.isDestroyed) {
      throw BridgeFailure("missingActivity", "A foreground Activity is required for this Web Funnel operation")
    }
    return activity
  }
  private fun cacheBreakoutSession(session: WebBreakoutSession) {
    cachedBreakoutSessions.remove(session.breakoutId)
    cachedBreakoutSessions[session.breakoutId] = session
    while (cachedBreakoutSessions.size > 64) {
      val oldest = cachedBreakoutSessions.keys.firstOrNull() ?: break
      cachedBreakoutSessions.remove(oldest)
    }
  }
  private fun resolveBreakoutSession(input: JSONObject): WebBreakoutSession {
    val breakoutId = input.nullableString("breakoutId") ?: throw BridgeFailure("invalidArgument", "Missing breakoutId")
    val entryUrl = input.nullableString("entryUrl") ?: throw BridgeFailure("invalidArgument", "Missing entryUrl")
    if (!input.has("expiresAtMs") || input.isNull("expiresAtMs")) throw BridgeFailure("invalidArgument", "Missing expiresAtMs")
    val expiresAtMs = input.getLong("expiresAtMs")
    val cached = cachedBreakoutSessions[breakoutId]
    if (cached != null && cached.entryUrl == entryUrl && cached.expiresAtMillis == expiresAtMs) return cached
    throw WebFunnelException(
      code = "breakout_identity_mismatch",
      message = "Breakout checkout session is no longer active or belongs to a different account; prepare a fresh session.",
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
private class BridgeFailure(val code: String, message: String) : IllegalStateException(message)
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
internal fun WebClaimRedemptionResult.toWire(): Map<String, Any?> = mapOf(
  "status" to status,
  "outcome" to outcome,
  "kind" to kind,
  "isBreakoutReturn" to isBreakoutReturn,
  "personId" to personId,
  "verifiedEmail" to verifiedEmail,
  "stripeCustomerId" to stripeCustomerId,
  "entitlements" to entitlements,
  "features" to features.mapValues { (_, access) ->
    mapOf("active" to access.active, "unlimited" to access.unlimited, "balance" to access.balance, "endsAtMs" to access.endsAtMillis)
  },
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
  "breakoutId" to breakoutId,
)
internal fun WebBreakoutSession.toWire(): Map<String, Any?> = mapOf(
  "breakoutId" to breakoutId,
  "entryUrl" to entryUrl,
  "expiresAtMs" to expiresAtMillis,
)
private fun parseBreakoutRequest(input: JSONObject): WebBreakoutRequest {
  val experienceId = input.nullableString("experienceId")?.trim()
  val productId = input.nullableString("productId")?.trim()
  if (experienceId.isNullOrEmpty() || productId.isNullOrEmpty()) throw BridgeFailure("invalidArgument", "experienceId and productId are required")
  val state = LinkedHashMap<String, AppActionValue>()
  input.optJSONObject("screenState")?.let { obj ->
    val keys = obj.keys()
    while (keys.hasNext()) {
      val key = keys.next()
      val item = obj.get(key)
      state[key] = if (item is JSONObject && item.has("kind")) {
        when (item.getString("kind")) {
          "string" -> AppActionValue.String(item.getString("value"))
          "integer" -> {
            val l = item.getString("value").toLong()
            AppActionValue.Int(l)
          }
          "number" -> {
            val d = item.getDouble("value")
            if (!d.isFinite()) throw BridgeFailure("invalidArgument", "screenState.$key must be finite")
            AppActionValue.Double(d)
          }
          "boolean" -> AppActionValue.Bool(item.getBoolean("value"))
          else -> throw BridgeFailure("invalidArgument", "Unknown scalar kind")
        }
      } else {
        when (item) {
          is String -> AppActionValue.String(item)
          is Boolean -> AppActionValue.Bool(item)
          is Int -> AppActionValue.Int(item.toLong())
          is Long -> AppActionValue.Int(item)
          is Number -> {
            val dbl = item.toDouble()
            if (!dbl.isFinite()) throw BridgeFailure("invalidArgument", "screenState.$key must be finite")
            if (dbl % 1.0 == 0.0 && dbl >= -9007199254740991.0 && dbl <= 9007199254740991.0) AppActionValue.Int(dbl.toLong()) else AppActionValue.Double(dbl)
          }
          else -> throw BridgeFailure("invalidArgument", "screenState.$key must be a scalar value")
        }
      }
    }
  }
  return WebBreakoutRequest(
    experienceId = experienceId,
    productId = productId,
    variantId = input.nullableString("variantId"),
    locale = input.nullableString("locale"),
    screenState = state,
    customerEmail = input.nullableString("customerEmail"),
  )
}
