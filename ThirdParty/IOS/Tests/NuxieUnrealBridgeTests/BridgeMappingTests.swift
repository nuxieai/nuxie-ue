import XCTest
@_spi(Testing) import Nuxie
@testable import NuxieUnrealBridge

final class BridgeMappingTests: XCTestCase {
  func testHostEndpointWorksIndependentlyOfNativeBuildConfiguration() throws {
    let config = NuxieConfiguration(apiKey: "test-key")
    try applyHostTestingEndpoint(["environment": "development", "testingApiEndpoint": "http://127.0.0.1:21384"], to: config)
    XCTAssertEqual(config.testingOverrides.apiEndpoint, URL(string: "http://127.0.0.1:21384"))
  }

  func testHostEndpointRejectsProductionAndInvalidURLs() {
    for input: [String: Any] in [
      ["environment": "production", "testingApiEndpoint": "https://localhost"],
      ["environment": "development", "testingApiEndpoint": "file:///tmp/endpoint"],
      ["environment": "development", "testingApiEndpoint": "relative/path"],
      ["environment": "development", "testingApiEndpoint": "https://user:password@localhost"],
      ["environment": "development", "testingApiEndpoint": 123]
    ] {
      let config = NuxieConfiguration(apiKey: "test-key")
      XCTAssertThrowsError(try applyHostTestingEndpoint(input, to: config))
      XCTAssertNil(config.testingOverrides.apiEndpoint)
    }
  }

  func testMissingHostEndpointPreservesNativeConfiguration() throws {
    let config = NuxieConfiguration(apiKey: "test-key")
    try applyHostTestingEndpoint(["environment": "production"], to: config)
    XCTAssertNil(config.testingOverrides.apiEndpoint)
  }

  func testRestoreHasBoundedSettlement() async {
    let bridge = NuxiePurchaseDelegateBridge(timeoutSeconds: 0.01) { _, _ in true }
    let result = await bridge.restorePurchases()
    guard case .failed = result else { return XCTFail("Missing controller reply must time out") }
  }

  func testRestoreCorrelationAndDuplicateCompletion() async {
    var bridge: NuxiePurchaseDelegateBridge!
    bridge = NuxiePurchaseDelegateBridge { name, payload in
      XCTAssertEqual(name, "restore")
      let id = payload["requestId"] as! String
      bridge.completeRestore(requestId: "wrong-id", payload: ["type": "failed"])
      bridge.completeRestore(requestId: id, payload: ["type": "restored"])
      bridge.completeRestore(requestId: id, payload: ["type": "failed"])
      return true
    }
    let result = await bridge.restorePurchases()
    guard case .restored = result else { return XCTFail("Matching first result wins") }
  }

  func testSyncFeatureAccessAndSpendResultDictionariesPreserveNullsAndIntegers() throws {
    let ends = Date(timeIntervalSince1970: 1_700_000_000)
    let access = FeatureAccess(
      featureId: "credits",
      allowed: true,
      isMetered: true,
      unlimited: false,
      balance: 12,
      ends: ends,
      staleAt: nil
    )
    let accessDict = featureAccessDictionary(access)
    XCTAssertEqual(accessDict["featureId"] as? String, "credits")
    XCTAssertEqual(accessDict["allowed"] as? Bool, true)
    XCTAssertEqual(accessDict["isMetered"] as? Bool, true)
    XCTAssertEqual(accessDict["unlimited"] as? Bool, false)
    XCTAssertEqual(accessDict["balance"] as? Int, 12)
    XCTAssertEqual(accessDict["endsAtMs"] as? Int64, 1_700_000_000_000)
    XCTAssertTrue(accessDict["staleAtMs"] is NSNull)

    let spend = SpendResult(
      featureId: "credits",
      operation: "op-1",
      amount: 3,
      spent: false,
      reason: "not_enough",
      balance: 2,
      unlimited: false
    )
    let spendDict = spendResultDictionary(spend)
    XCTAssertEqual(spendDict["featureId"] as? String, "credits")
    XCTAssertEqual(spendDict["operation"] as? String, "op-1")
    XCTAssertEqual(spendDict["amount"] as? Int, 3)
    XCTAssertEqual(spendDict["spent"] as? Bool, false)
    XCTAssertEqual(spendDict["reason"] as? String, "not_enough")
    XCTAssertEqual(spendDict["balance"] as? Int, 2)
    XCTAssertEqual(spendDict["unlimited"] as? Bool, false)
  }

  func testPurchaseDelegateAllowsNilPlacementIdForNuxExperiences() async {
    var bridge: NuxiePurchaseDelegateBridge!
    var observedPlacement: Any?
    bridge = NuxiePurchaseDelegateBridge { name, payload in
      XCTAssertEqual(name, "purchase")
      let product = payload["product"] as? [String: Any]
      observedPlacement = product?["placementId"]
      let id = payload["requestId"] as! String
      bridge.completePurchase(requestId: id, payload: ["type": "cancelled"])
      return true
    }
    let product = StoreProduct(
      productId: "com.example.pro",
      storeProductId: "com.example.pro",
      placementId: nil,
      name: "Pro",
      price: "$9.99",
      period: .month
    )
    let result = await bridge.purchase(product: product)
    guard case .cancelled = result else { return XCTFail("Expected cancelled result") }
    XCTAssertTrue(observedPlacement is NSNull)
  }

  func testWebSurfaceSessionAndClaimDictionariesEncodeAllFields() throws {
    let claim = WebClaimRedemptionResult(
      status: "redeemed",
      outcome: "merged",
      kind: "web_session_return",
      personId: "per_1",
      entitlements: ["pro": true],
      customerProperties: ["tier": .string("yearly"), "steps": .int(3)],
      authoredExperienceId: "onboarding",
      returnRoute: "/done",
      returnParams: ["plan": "yearly"],
      returnMode: .replace,
      persistedState: ["paid": .bool(true), "meta": .object(["count": .int(2)])],
      sessionId: "wss_123",
      cancelled: false
    )
    let claimDict = webClaimRedemptionDictionary(claim)
    XCTAssertEqual(claimDict["kind"] as? String, "web_session_return")
    XCTAssertEqual(claimDict["isWebSessionReturn"] as? Bool, true)
    XCTAssertEqual(claimDict["authoredExperienceId"] as? String, "onboarding")
    XCTAssertEqual(claimDict["returnRoute"] as? String, "/done")
    XCTAssertEqual(claimDict["returnMode"] as? String, "replace")
    XCTAssertEqual(claimDict["sessionId"] as? String, "wss_123")
    XCTAssertEqual(claimDict["cancelled"] as? Bool, false)
    let persisted = claimDict["persistedState"] as? [String: Any]
    XCTAssertEqual(persisted?["paid"] as? Bool, true)

    let session = WebSession(
      sessionId: "wss_123",
      sessionUrl: URL(string: "https://calm.nuxie.app/s/tok")!,
      expiresAt: Date(timeIntervalSince1970: 1_800_000_000),
      precreatedStripeSessionId: "cs_test_1"
    )
    let sessionDict = webSessionDictionary(session)
    XCTAssertEqual(sessionDict["sessionId"] as? String, "wss_123")
    XCTAssertEqual(sessionDict["sessionUrl"] as? String, "https://calm.nuxie.app/s/tok")
    XCTAssertEqual(sessionDict["expiresAtMs"] as? Int64, 1_800_000_000_000)
    XCTAssertEqual(sessionDict["precreatedStripeSessionId"] as? String, "cs_test_1")

    let status = WebSessionStatus(
      sessionId: "wss_123",
      status: .completed,
      authoredExperienceId: "onboarding",
      targetRoute: "checkout",
      returnRoute: "/done",
      returnParams: ["plan": "yearly"],
      returnMode: .go,
      persistedState: ["paid": .bool(true)],
      claimToken: "tok_9",
      completedAt: Date(timeIntervalSince1970: 1_799_999_000),
      expiresAt: Date(timeIntervalSince1970: 1_800_000_000)
    )
    let statusDict = webSessionStatusDictionary(status)
    XCTAssertEqual(statusDict["status"] as? String, "completed")
    XCTAssertEqual(statusDict["returnMode"] as? String, "go")
    XCTAssertEqual(statusDict["claimToken"] as? String, "tok_9")
    XCTAssertEqual(statusDict["completedAtMs"] as? Int64, 1_799_999_000_000)
    XCTAssertEqual(statusDict["expiresAtMs"] as? Int64, 1_800_000_000_000)
  }

  @MainActor
  func testDelegateBridgeForwardsWebClaimFailure() {
    var emittedName: String?
    var emittedPayload: [String: Any]?
    let delegate = NuxieDelegateBridge { name, payload in
      emittedName = name
      emittedPayload = payload
    }
    delegate.nuxie(
      NuxieSDK.shared,
      didFailWebClaim: WebFunnelError(
        code: "claim_expired",
        message: "Expired",
        statusCode: 410,
        manageURL: URL(string: "https://calm.nuxie.app/manage"),
        retryAfter: 2.5,
        isRetryable: false
      )
    )
    XCTAssertEqual(emittedName, "webClaimFailed")
    XCTAssertEqual(emittedPayload?["code"] as? String, "claim_expired")
    XCTAssertEqual(emittedPayload?["statusCode"] as? Int, 410)
    XCTAssertEqual(emittedPayload?["manageUrl"] as? String, "https://calm.nuxie.app/manage")
    XCTAssertEqual(emittedPayload?["retryAfterMs"] as? Int64, 2500)
    XCTAssertEqual(emittedPayload?["isWebFunnelError"] as? Bool, true)
  }

  @MainActor
  func testPreparedWebSessionCacheConsumesOnce() throws {
    let runtime = NuxieUnrealRuntime()
    let session = WebSession(
      sessionId: "wss_once",
      sessionUrl: URL(string: "https://calm.nuxie.app/s/once")!,
      expiresAt: Date(timeIntervalSince1970: 1_900_000_000),
      precreatedStripeSessionId: "cs_once"
    )
    let wire: [String: Any] = [
      "sessionId": "wss_once",
      "sessionUrl": "https://calm.nuxie.app/s/once",
      "expiresAtMs": Int64(1_900_000_000_000),
      "precreatedStripeSessionId": "cs_once",
    ]
    runtime.cacheWebSession(session)
    let resolved = try runtime.takeWebSession(wire)
    XCTAssertEqual(resolved.sessionId, "wss_once")

    XCTAssertThrowsError(try runtime.takeWebSession(wire)) { error in
      guard let webError = error as? WebFunnelError else {
        return XCTFail("Expected WebFunnelError")
      }
      XCTAssertEqual(webError.code, "web_session_identity_mismatch")
    }
  }
}
