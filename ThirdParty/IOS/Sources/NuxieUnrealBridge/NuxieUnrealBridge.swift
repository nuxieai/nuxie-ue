import Foundation
import Combine
@_spi(Testing) import Nuxie

@objc(NuxieUnrealRuntime)
public final class NuxieUnrealRuntime: NSObject {
  private let eventLock = NSLock()
  private var eventContext: (session: String, generation: String)?
  private var emitter: ((String) -> Bool)?
  @objc public var emit: ((String) -> Bool)? {
    get { eventLock.withLock { emitter } }
    set { eventLock.withLock { emitter = newValue } }
  }
  private var session: String?
  private var snapshotSubscription: AnyCancellable?
  private var cachedWebSessions: [String: WebSession] = [:]
  private var cachedWebSessionOrder: [String] = []
  private static weak var owner: NuxieUnrealRuntime?
  private static var configurationKey: String?
  private lazy var purchases = NuxiePurchaseDelegateBridge { [weak self] name, payload in
    self?.send(name, payload) ?? false
  }
  private lazy var standalone = UnrealNuxStandaloneBridge { [weak self] json in
    guard let self else { return false }
    let callback = self.eventLock.withLock { self.emitter }
    return callback?(json) ?? false
  }
  @MainActor private lazy var delegate = NuxieDelegateBridge { [weak self] name, payload in _ = self?.send(name, payload) }

  @objc public func invalidate() {
    Task { @MainActor in
      self.snapshotSubscription?.cancel()
      self.purchases.cancelPending()
      self.clearWebSessionCache()
      self.standalone.cancelAll(reason: "runtime_invalidated")
      self.session = nil
      self.eventLock.withLock { self.eventContext = nil }
      self.emit = nil
      if Self.owner === self {
        NuxieSDK.shared.delegate = nil
        Self.owner = nil
      }
    }
  }

  @discardableResult private func send(_ name: String, _ payload: [String: Any]) -> Bool {
    // Capture the generation before crossing threads; never relabel an already queued event.
    let (context, callback) = eventLock.withLock { (eventContext, emitter) }
    guard let context, let callback,
      let json = try? encode(["session": context.session, "identityGeneration": context.generation,
        "name": name, "payload": payload]) else { return false }
    return callback(json)
  }

  @MainActor private func snapshot(_ value: FeatureInfo.Snapshot) -> [String: Any] {
    eventLock.withLock { eventContext = session.map { ($0, String(value.identityGeneration)) } }
    return ["identityGeneration": String(value.identityGeneration), "revision": String(value.revision),
     "state": String(describing: value.state), "all": value.all.mapValues(featureAccessDictionary)]
  }

  @objc public func invoke(_ method: String, arguments: [String: Any],
    resolve: @escaping (Any?) -> Void, reject: @escaping (String, String, NSError?) -> Void) {
    Task { @MainActor in
      do {
        switch method {
        case "nuxPreload":
          try await self.standalone.preload(sourceJson: try required(arguments, "sourceJson"))
          resolve(nil); return
        case "nuxPresent":
          try await self.standalone.present(startPayloadJson: try required(arguments, "startPayloadJson"))
          resolve(nil); return
        case "nuxUpdateResources":
          try self.standalone.updateResources(sessionId: try required(arguments, "sessionId"), resourcesJson: try required(arguments, "resourcesJson"))
          resolve(nil); return
        case "nuxSetColorScheme":
          try self.standalone.setColorScheme(sessionId: try required(arguments, "sessionId"), colorScheme: try required(arguments, "colorScheme"))
          resolve(nil); return
        case "nuxUpdateHandlers":
          try self.standalone.updateHandlers(sessionId: try required(arguments, "sessionId"), handlersJson: try required(arguments, "handlersJson"))
          resolve(nil); return
        case "nuxDismiss":
          await self.standalone.dismiss(sessionId: try required(arguments, "sessionId"), reason: arguments["reason"] as? String)
          resolve(nil); return
        case "nuxDetach":
          self.standalone.cancelAll(reason: "runtime_detached")
          resolve(nil); return
        case "completeNuxExternCall":
          self.standalone.completeExternCall(requestId: try required(arguments, "requestId"), resultJson: try required(arguments, "resultJson"))
          resolve(nil); return
        case "completeNuxStoreProduct":
          self.standalone.completeStoreProduct(requestId: try required(arguments, "requestId"), responseJson: try required(arguments, "responseJson"))
          resolve(nil); return
        case "completeNuxStoreHas":
          self.standalone.completeStoreHas(requestId: try required(arguments, "requestId"), responseJson: try required(arguments, "responseJson"))
          resolve(nil); return
        case "completeNuxStoreStatus":
          self.standalone.completeStoreStatus(requestId: try required(arguments, "requestId"), status: try required(arguments, "status"))
          resolve(nil); return
        default: break
        }
        if method != "configure" && method != "canHandleWebClaimUrl" {
          guard Self.owner === self, let session = self.session, arguments["session"] as? String == session else {
            throw failure("sessionExpired", "Configure Nuxie in this Unreal runtime before calling its API")
          }
        }
        let sdk = NuxieSDK.shared
        switch method {
        case "configure":
          let input = try object(arguments["configuration"])
          guard input["contract"] as? Int == 1 else { throw failure("incompatibleBridge", "Rebuild the app with the matching Nuxie native module") }
          let session = try required(input, "session")
          let apiKey = try required(input, "apiKey")
          var keyInput = input; keyInput.removeValue(forKey: "session")
          let key = try encode(keyInput)
          if let owner = Self.owner, owner !== self { throw failure("engineAlreadyAttached", "Another runtime owns Nuxie") }
          if let previous = Self.configurationKey, previous != key { throw failure("alreadyConfigured", "Shutdown before changing Nuxie configuration") }
          if sdk.isSetup && Self.configurationKey == nil { throw failure("alreadyConfigured", "Nuxie was configured outside Unreal") }
          Self.owner = self
          self.session = session
          self.purchases.cancelPending()
          self.snapshotSubscription?.cancel()
          self.clearWebSessionCache()
          let config = NuxieConfiguration(apiKey: apiKey)
          config.environment = input["environment"] as? String == "development" ? .development : .production
          switch input["logLevel"] as? String {
          case "verbose": config.logLevel = .verbose
          case "debug": config.logLevel = .debug
          case "info": config.logLevel = .info
          case "error": config.logLevel = .error
          case "none": config.logLevel = .none
          default: config.logLevel = .warning
          }
          config.experiencesEnabled = input["experiencesEnabled"] as? Bool ?? true
          config.purchaseHandlingMode = input["purchaseHandlingMode"] as? String == "observer" ? .observer : .full
          config.purchaseDelegate = input["externalBilling"] as? Bool == true ? self.purchases : nil
          try applyHostTestingEndpoint(input, to: config)
          sdk.delegate = self.delegate
          if sdk.isSetup { sdk.setPurchaseDelegate(config.purchaseDelegate) }
          else { try sdk.setup(with: config) }
          Self.configurationKey = key
          self.snapshotSubscription = sdk.features.$snapshot.sink { [weak self] value in
            guard let self else { return }
            self.send("features", self.snapshot(value))
          }
          resolve(try encode(["contract": 1, "session": session, "nativeVersion": sdk.version,
            "snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "shutdown":
          self.eventLock.withLock { self.eventContext = nil }
          self.snapshotSubscription?.cancel()
          self.purchases.cancelPending()
          self.clearWebSessionCache()
          await sdk.shutdown()
          sdk.delegate = nil
          self.session = nil; Self.owner = nil; Self.configurationKey = nil
          resolve(nil)
        case "identify":
          self.clearWebSessionCache()
          let options = try object(arguments["properties"])
          sdk.identify(try required(arguments, "customerId"), userProperties: options["properties"] as? [String: Any],
            userPropertiesSetOnce: options["propertiesSetOnce"] as? [String: Any])
          resolve(try encode(["snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "reset":
          self.clearWebSessionCache()
          await sdk.reset()
          resolve(try encode(["snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "getIdentity": resolve(try encode(["distinctId": sdk.getDistinctId(), "anonymousId": sdk.getAnonymousId(), "isIdentified": sdk.isIdentified]))
        case "trigger": sdk.trigger(try required(arguments, "event"), properties: try object(arguments["properties"])); resolve(nil)
        case "dismiss": await sdk.dismiss(); resolve(nil)
        case "navigate":
          let rawURL = try required(arguments, "url")
          guard let url = URL(string: rawURL) else { throw failure("invalidArgument", "Invalid navigation URL") }
          resolve(try encode(["handled": sdk.navigate(to: url)]))
        case "canHandleWebClaimUrl":
          guard let rawUrl = arguments["url"] as? String,
                !rawUrl.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty,
                let url = URL(string: rawUrl) else {
            resolve(try encode(["canHandle": false]))
            return
          }
          let options = try object(arguments["options"])
          let param = try optionalString(options["claimQueryParameter"])
          resolve(try encode(["canHandle": sdk.canHandleWebClaimURL(url, claimQueryParameter: param)]))
        case "handleDeepLink":
          let rawUrl = try required(arguments, "url")
          let options = try object(arguments["options"])
          let param = try optionalString(options["claimQueryParameter"])
          guard let url = URL(string: rawUrl) else {
            resolve(try encode(["result": NSNull()]))
            return
          }
          let deepLinkResult = try await sdk.handleDeepLink(url, claimQueryParameter: param)
          let claim: WebClaimRedemptionResult?
          if case .some(.webClaim(let redeemed)) = deepLinkResult {
            claim = redeemed
          } else {
            claim = nil
          }
          resolve(try encode(["result": nuxieNullable(claim.map(webClaimRedemptionDictionary))]))
        case "handleIntent":
          _ = try object(arguments["options"])
          resolve(try encode(["result": NSNull()]))
        case "redeemWebClaimUrl":
          let rawUrl = try required(arguments, "url")
          let options = try object(arguments["options"])
          let param = try optionalString(options["claimQueryParameter"])
          guard let url = URL(string: rawUrl) else {
            throw WebFunnelError(
              code: "invalid_url",
              message: "URL does not carry a valid web claim token.",
              isRetryable: false
            )
          }
          let result = try await sdk.redeemWebClaim(url: url, claimQueryParameter: param)
          resolve(try encode(webClaimRedemptionDictionary(result)))
        case "redeemWebClaimToken":
          let token = try required(arguments, "token")
          let result = try await sdk.redeemWebClaim(token: token)
          resolve(try encode(webClaimRedemptionDictionary(result)))
        case "prepareWebSession":
          let request = try parseWebSessionRequest(try object(arguments["request"]))
          let prepared = try await sdk.prepareWebSession(request)
          self.cacheWebSession(prepared)
          resolve(try encode(webSessionDictionary(prepared)))
        case "openWebSession":
          let request = try parseWebSessionRequest(try object(arguments["request"]))
          let opened = try await sdk.openWebSession(request)
          self.evictWebSession(opened.sessionId)
          resolve(try encode(webSessionDictionary(opened)))
        case "openPreparedWebSession":
          let activeSession = self.session
          let startGeneration = sdk.features.snapshot.identityGeneration
          let resolved = try self.takeWebSession(try object(arguments["webSession"]))
          do {
            try await sdk.openWebSession(resolved)
          } catch {
            if let webError = error as? WebFunnelError, webError.isRetryable,
               Self.owner === self, self.session == activeSession,
               sdk.features.snapshot.identityGeneration == startGeneration {
              self.cacheWebSession(resolved)
            }
            throw error
          }
          resolve(nil)
        case "getWebSessionStatus":
          let sessionId = try required(arguments, "sessionId")
          let status = try await sdk.getWebSessionStatus(sessionId: sessionId)
          resolve(try encode(webSessionStatusDictionary(status)))
        case "reconcilePendingWebSession":
          await sdk.reconcilePendingWebSession()
          resolve(nil)
        case "hasFeature":
          let options = try object(arguments["options"])
          let requiredBalance = try positiveInt(options["requiredBalance"], default: 1, key: "requiredBalance")
          let refresh = options["refresh"] as? Bool ?? false
          let access = try await sdk.hasFeature(try required(arguments, "featureId"),
            requiredBalance: requiredBalance, refresh: refresh)
          resolve(try encode(featureAccessDictionary(access)))
        case "spendFeature":
          let options = try object(arguments["options"])
          let amount = try positiveInt(options["amount"], default: 1, key: "amount")
          let operation = try required(options, "operation")
          let result = try await sdk.spendFeature(try required(arguments, "featureId"),
            amount: amount, operation: operation)
          resolve(try encode(spendResultDictionary(result)))
        case "refreshFeatures":
          let features = try await sdk.refreshFeatures()
          resolve(try encode(["all": features.mapValues(featureAccessDictionary)]))
        case "completePurchase": self.purchases.completePurchase(requestId: try required(arguments, "requestId"), payload: try object(arguments["result"])); resolve(nil)
        case "completeRestore": self.purchases.completeRestore(requestId: try required(arguments, "requestId"), payload: try object(arguments["result"])); resolve(nil)
        default: throw failure("invalidMethod", "Unsupported bridge method")
        }
      } catch {
        if method == "configure", !NuxieSDK.shared.isSetup {
          self.snapshotSubscription?.cancel(); self.purchases.cancelPending()
          self.session = nil
      self.eventLock.withLock { self.eventContext = nil }
          if Self.owner === self { Self.owner = nil; NuxieSDK.shared.delegate = nil }
        }
        if let webError = error as? WebFunnelError {
          var userInfo = webFunnelErrorDictionary(webError)
          userInfo[NSLocalizedDescriptionKey] = webError.message
          let nsError = NSError(domain: "ai.nuxie.webfunnel", code: webError.statusCode ?? 1, userInfo: userInfo)
          reject(webError.code, webError.message, nsError)
          return
        }
        let (code, message) = UnrealNuxStandaloneBridge.errorCodeAndMessage(error)
        let nsError = error as NSError
        reject(nsError.userInfo["code"] as? String ?? (code == "nuxError" ? "nativeError" : code), message, nsError)
      }
    }
  }

  @MainActor func cacheWebSession(_ session: WebSession) {
    if let index = cachedWebSessionOrder.firstIndex(of: session.sessionId) {
      cachedWebSessionOrder.remove(at: index)
    }
    cachedWebSessionOrder.append(session.sessionId)
    cachedWebSessions[session.sessionId] = session
    while cachedWebSessionOrder.count > 64 {
      let oldest = cachedWebSessionOrder.removeFirst()
      cachedWebSessions.removeValue(forKey: oldest)
    }
  }

  @MainActor func evictWebSession(_ sessionId: String) {
    cachedWebSessions.removeValue(forKey: sessionId)
    if let index = cachedWebSessionOrder.firstIndex(of: sessionId) {
      cachedWebSessionOrder.remove(at: index)
    }
  }

  @MainActor private func clearWebSessionCache() {
    cachedWebSessions.removeAll()
    cachedWebSessionOrder.removeAll()
  }

  @MainActor func takeWebSession(_ input: [String: Any]) throws -> WebSession {
    let sessionId = try required(input, "sessionId")
    let rawUrl = try required(input, "sessionUrl")
    guard let sessionUrl = URL(string: rawUrl) else { throw failure("invalidArgument", "Invalid sessionUrl") }
    guard let expiresAtMs = try optionalInt64(input["expiresAtMs"]) else { throw failure("invalidArgument", "Missing expiresAtMs") }
    let precreatedStripeSessionId = try optionalString(input["precreatedStripeSessionId"])
    if let cached = cachedWebSessions[sessionId],
       cached.sessionUrl.absoluteString == sessionUrl.absoluteString,
       Int64((cached.expiresAt.timeIntervalSince1970 * 1_000).rounded()) == expiresAtMs,
       cached.precreatedStripeSessionId == precreatedStripeSessionId {
      evictWebSession(sessionId)
      return cached
    }
    throw WebFunnelError(
      code: "web_session_identity_mismatch",
      message: "Web session is no longer active or belongs to a different account; prepare a fresh session.",
      isRetryable: false
    )
  }
}

private func failure(_ code: String, _ message: String) -> NSError {
  NSError(domain: "ai.nuxie.unreal", code: 1, userInfo: ["code": code, NSLocalizedDescriptionKey: message])
}
private func required(_ object: [String: Any], _ key: String) throws -> String {
  guard let value = object[key] as? String, !value.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
    throw failure("invalidArgument", "Missing or empty \(key)")
  }
  return value
}
private func positiveInt(_ raw: Any?, default fallback: Int, key: String) throws -> Int {
  guard let raw, !(raw is NSNull) else { return fallback }
  guard let number = raw as? NSNumber, CFGetTypeID(number) != CFBooleanGetTypeID() else {
    throw failure("invalidArgument", "Expected integer \(key)")
  }
  let double = number.doubleValue
  guard double.isFinite, double == floor(double), double >= 1, double <= Double(Int32.max) else {
    throw failure("invalidArgument", "Expected positive 32-bit integer \(key)")
  }
  return Int(double)
}
private func object(_ raw: Any?) throws -> [String: Any] {
  guard let raw = raw as? String, let data = raw.data(using: .utf8),
    let value = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
    throw failure("invalidArgument", "Expected a JSON object")
  }
  return value
}
private func encode(_ value: [String: Any]) throws -> String {
  String(decoding: try JSONSerialization.data(withJSONObject: value, options: [.sortedKeys]), as: UTF8.self)
}
private func optionalString(_ raw: Any?) throws -> String? {
  guard let raw, !(raw is NSNull) else { return nil }
  guard let value = raw as? String else { throw failure("invalidArgument", "Expected a string") }
  let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
  return trimmed.isEmpty ? nil : trimmed
}
private func optionalInt64(_ raw: Any?) throws -> Int64? {
  guard let raw, !(raw is NSNull) else { return nil }
  guard let number = raw as? NSNumber, CFGetTypeID(number) != CFBooleanGetTypeID() else { throw failure("invalidArgument", "Expected an integer") }
  return number.int64Value
}
private func parseWebJSONValue(_ raw: Any, depth: Int = 0) throws -> WebJSONValue {
  guard depth <= 32 else { throw failure("invalidArgument", "persistedState exceeds maximum nesting depth of 32") }
  if raw is NSNull { return .null }
  if let str = raw as? String { return .string(str) }
  if let num = raw as? NSNumber {
    if CFGetTypeID(num) == CFBooleanGetTypeID() { return .bool(num.boolValue) }
    let dbl = num.doubleValue
    guard dbl.isFinite else { throw failure("invalidArgument", "persistedState contains a non-finite number") }
    let signed = num.int64Value
    if !CFNumberIsFloatType(num),
       NSNumber(value: signed).compare(num) == .orderedSame,
       let exact = Int(exactly: signed) {
      return .int(exact)
    }
    if floor(dbl) == dbl, dbl >= -9_007_199_254_740_991.0, dbl <= 9_007_199_254_740_991.0 {
      return .int(Int(dbl))
    }
    return .double(dbl)
  }
  if let arr = raw as? [Any] {
    return .array(try arr.map { try parseWebJSONValue($0, depth: depth + 1) })
  }
  if let dict = raw as? [String: Any] {
    var out: [String: WebJSONValue] = [:]
    out.reserveCapacity(dict.count)
    for (k, v) in dict {
      out[k] = try parseWebJSONValue(v, depth: depth + 1)
    }
    return .object(out)
  }
  throw failure("invalidArgument", "Unsupported JSON value in persistedState")
}

private func parseWebSessionRequest(_ input: [String: Any]) throws -> WebSessionRequest {
  var targetParams: [String: String]? = nil
  if let rawParams = input["targetParams"], !(rawParams is NSNull) {
    guard let map = rawParams as? [String: Any] else { throw failure("invalidArgument", "targetParams must be an object") }
    var parsed: [String: String] = [:]
    parsed.reserveCapacity(map.count)
    for (k, v) in map {
      guard let s = v as? String else { throw failure("invalidArgument", "targetParams.\(k) must be a string") }
      parsed[k] = s
    }
    targetParams = parsed
  }
  var persistedState: [String: WebJSONValue]? = nil
  if let rawState = input["persistedState"], !(rawState is NSNull) {
    guard let map = rawState as? [String: Any] else { throw failure("invalidArgument", "persistedState must be an object") }
    var parsed: [String: WebJSONValue] = [:]
    parsed.reserveCapacity(map.count)
    for (k, v) in map {
      parsed[k] = try parseWebJSONValue(v, depth: 1)
    }
    persistedState = parsed
  }
  return WebSessionRequest(
    authoredExperienceId: try optionalString(input["authoredExperienceId"]),
    experienceId: try optionalString(input["experienceId"]),
    experienceVersionId: try optionalString(input["experienceVersionId"]),
    targetRoute: try optionalString(input["targetRoute"]),
    targetParams: targetParams,
    targetQuery: try optionalString(input["targetQuery"]),
    persistedState: persistedState,
    productId: try optionalString(input["productId"]),
    locale: try optionalString(input["locale"]),
    customerEmail: try optionalString(input["customerEmail"])
  )
}

@MainActor private func identityDictionary() -> [String: Any] {
  let sdk = NuxieSDK.shared
  return ["distinctId": sdk.getDistinctId(), "anonymousId": sdk.getAnonymousId(), "isIdentified": sdk.isIdentified]
}

// Private transport input: only a non-Shipping Unreal Development host emits this field.
func applyHostTestingEndpoint(_ input: [String: Any], to configuration: NuxieConfiguration) throws {
  guard let value = input["testingApiEndpoint"] else { return }
  guard input["environment"] as? String == "development",
    let endpoint = value as? String, let url = URL(string: endpoint),
    ["http", "https"].contains(url.scheme?.lowercased() ?? ""),
    let host = url.host, !host.isEmpty, url.user == nil, url.password == nil else {
    throw failure("invalidArgument", "Local testing requires a Development environment and an HTTP(S) endpoint")
  }
  configuration.testingOverrides.apiEndpoint = url
}
