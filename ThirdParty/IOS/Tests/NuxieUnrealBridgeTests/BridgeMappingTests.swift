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
}
