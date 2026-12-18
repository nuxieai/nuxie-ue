import Foundation

func nuxieNullable(_ value: Any?) -> Any {
  value ?? NSNull()
}

#if canImport(Nuxie)
import Nuxie

@MainActor
final class NuxieDelegateBridge: NuxieDelegate {
  private let emit: (String, [String: Any]) -> Void

  init(emit: @escaping (String, [String: Any]) -> Void) {
    self.emit = emit
  }

  func nuxie(_ sdk: NuxieSDK, didRequestAppAction action: AppAction) {
    emit(
      "appAction",
      [
        "name": action.name,
        "payload": nuxieNullable(action.payload?.mapValues(appActionValue)),
        "experience": [
          "experienceId": action.experience.experienceId,
          "experienceVersion": nuxieNullable(action.experience.experienceVersion),
        ],
      ]
    )
  }

  func nuxie(_ sdk: NuxieSDK, didRedeemWebClaim result: WebClaimRedemptionResult) {
    emit("webClaimRedeemed", webClaimRedemptionDictionary(result))
  }

  func nuxie(_ sdk: NuxieSDK, didFailWebClaim error: WebFunnelError) {
    emit("webClaimFailed", webFunnelErrorDictionary(error))
  }
}

func featureAccessDictionary(_ access: FeatureAccess) -> [String: Any] {
  [
    "featureId": access.featureId,
    "allowed": access.allowed,
    "isMetered": access.isMetered,
    "unlimited": access.unlimited,
    "balance": nuxieNullable(access.balance),
    "endsAtMs": nuxieNullable(access.ends.map { Int64(($0.timeIntervalSince1970 * 1_000.0).rounded()) }),
    "staleAtMs": nuxieNullable(access.staleAt.map { Int64(($0.timeIntervalSince1970 * 1_000.0).rounded()) }),
  ]
}

func spendResultDictionary(_ result: SpendResult) -> [String: Any] {
  [
    "featureId": result.featureId,
    "operation": result.operation,
    "amount": result.amount,
    "spent": result.spent,
    "reason": nuxieNullable(result.reason),
    "balance": result.balance,
    "unlimited": result.unlimited,
  ]
}

func webJSONValueToFoundation(_ value: WebJSONValue) -> Any {
  switch value {
  case .null: return NSNull()
  case .bool(let b): return b
  case .int(let i): return i
  case .double(let d): return d
  case .string(let s): return s
  case .array(let arr): return arr.map(webJSONValueToFoundation)
  case .object(let dict): return dict.mapValues(webJSONValueToFoundation)
  }
}

func webFunnelErrorDictionary(_ error: WebFunnelError) -> [String: Any] {
  var dict: [String: Any] = [
    "isWebFunnelError": true,
    "code": error.code,
    "message": error.message,
    "isRetryable": error.isRetryable,
  ]
  if let statusCode = error.statusCode { dict["statusCode"] = statusCode }
  if let manageURL = error.manageURL { dict["manageUrl"] = manageURL.absoluteString }
  if let retryAfter = error.retryAfter {
    let ms = (retryAfter * 1_000).rounded()
    if ms.isFinite && ms >= 0 && ms < Double(Int64.max) { dict["retryAfterMs"] = Int64(ms) }
  }
  return dict
}

func webClaimRedemptionDictionary(_ result: WebClaimRedemptionResult) -> [String: Any] {
  let features = result.features.mapValues { access -> [String: Any] in
    [
      "active": access.active,
      "unlimited": access.unlimited,
      "balance": nuxieNullable(access.balance),
      "endsAtMs": nuxieNullable(access.endsAt.map { Int64(($0.timeIntervalSince1970 * 1_000.0).rounded()) }),
    ]
  }
  let webContext: [String: Any]? = result.webContext.map { ctx in
    [
      "experienceId": nuxieNullable(ctx.experienceId),
      "productId": nuxieNullable(ctx.productId),
      "returnScreen": nuxieNullable(ctx.returnScreen),
      "quizAnswers": ctx.quizAnswers.mapValues(appActionValue),
      "attribution": ctx.attribution,
      "values": ctx.values.mapValues(appActionValue),
    ]
  }
  return [
    "status": result.status,
    "outcome": result.outcome,
    "kind": result.kind,
    "isWebSessionReturn": result.isWebSessionReturn,
    "personId": nuxieNullable(result.personId),
    "verifiedEmail": nuxieNullable(result.verifiedEmail),
    "stripeCustomerId": nuxieNullable(result.stripeCustomerId),
    "entitlements": result.entitlements,
    "features": features,
    "customerProperties": result.customerProperties.mapValues(webJSONValueToFoundation),
    "webContext": nuxieNullable(webContext),
    "authoredExperienceId": nuxieNullable(result.authoredExperienceId),
    "returnRoute": nuxieNullable(result.returnRoute),
    "returnParams": nuxieNullable(result.returnParams),
    "returnMode": nuxieNullable(result.returnMode?.rawValue),
    "persistedState": nuxieNullable(result.persistedState?.mapValues(webJSONValueToFoundation)),
    "sessionId": nuxieNullable(result.sessionId),
    "cancelled": result.cancelled,
  ]
}

func webSessionDictionary(_ session: WebSession) -> [String: Any] {
  [
    "sessionId": session.sessionId,
    "sessionUrl": session.sessionUrl.absoluteString,
    "expiresAtMs": Int64((session.expiresAt.timeIntervalSince1970 * 1_000.0).rounded()),
    "precreatedStripeSessionId": nuxieNullable(session.precreatedStripeSessionId),
  ]
}

func webSessionStatusDictionary(_ status: WebSessionStatus) -> [String: Any] {
  [
    "sessionId": status.sessionId,
    "status": status.status.rawValue,
    "authoredExperienceId": nuxieNullable(status.authoredExperienceId),
    "targetRoute": nuxieNullable(status.targetRoute),
    "returnRoute": nuxieNullable(status.returnRoute),
    "returnParams": nuxieNullable(status.returnParams),
    "returnMode": nuxieNullable(status.returnMode?.rawValue),
    "persistedState": nuxieNullable(status.persistedState?.mapValues(webJSONValueToFoundation)),
    "claimToken": nuxieNullable(status.claimToken),
    "completedAtMs": nuxieNullable(status.completedAt.map { Int64(($0.timeIntervalSince1970 * 1_000.0).rounded()) }),
    "expiresAtMs": Int64((status.expiresAt.timeIntervalSince1970 * 1_000.0).rounded()),
  ]
}

private func appActionValue(_ value: AppActionValue) -> Any {
  switch value {
  case .string(let value): ["kind": "string", "value": value]
  case .int(let value): ["kind": "integer", "value": String(value)]
  case .double(let value): ["kind": "number", "value": value]
  case .bool(let value): ["kind": "boolean", "value": value]
  @unknown default: NSNull()
  }
}
#endif
