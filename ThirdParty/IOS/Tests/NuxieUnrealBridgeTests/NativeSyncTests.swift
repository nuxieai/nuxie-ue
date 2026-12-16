import Foundation
import XCTest
@_spi(Testing) import Nuxie
@testable import NuxieUnrealBridge

/// Exercises the shipped Unreal iOS bridge against an owned loopback Sync API server.
@MainActor
final class NativeSyncTests: XCTestCase {
  func testSyncBridgeLifecycleFeaturesSpendEventsNavigateAndReset() async throws {
    XCTAssertFalse(NuxieSDK.shared.isSetup)
    let fixture = try NativeSyncFixtureClient()
    let apiKey = "pk_test_unreal_sync_\(UUID().uuidString)"
    let customer = "unreal-sync-\(UUID().uuidString)"
    _ = try await fixture.post("/sync-test/register", ["apiKey": apiKey, "customerId": customer])

    let bridge = NuxieUnrealRuntime()
    var emitted: [[String: Any]] = []
    bridge.emit = { value in
      if let data = value.data(using: .utf8),
         let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
        emitted.append(object)
      }
      return true
    }

    let session = UUID().uuidString
    var observation: [String: Any] = [:]
    do {
      let configured = try await invoke(bridge, "configure", ["configuration": try json([
        "contract": 1,
        "session": session,
        "apiKey": apiKey,
        "environment": "development",
        "logLevel": "debug",
        "experiencesEnabled": true,
        "purchaseHandlingMode": "observer",
        "externalBilling": false,
        "testingApiEndpoint": fixture.endpoint.absoluteString,
      ])])
      let configuredObject = try decodeJSONObject(configured)
      XCTAssertEqual(configuredObject["contract"] as? Int, 1)
      XCTAssertEqual(configuredObject["session"] as? String, session)
      observation["nativeVersion"] = try XCTUnwrap(configuredObject["nativeVersion"] as? String)

      try await wait("Startup sync must publish authoritative feature readiness") {
        NuxieSDK.shared.features.state == .ready
      }

      _ = try await invoke(bridge, "identify", [
        "session": session,
        "customerId": customer,
        "properties": try json(["properties": ["tier": "beta"], "propertiesSetOnce": ["cohort": "v011"]]),
      ])
      try await wait("Identified customer must sync through /v1/sync") {
        let status = try await fixture.status(apiKey)
        let syncs = status["syncs"] as? [[String: Any]] ?? []
        return syncs.contains { ($0["resolvedId"] as? String) == customer }
          && NuxieSDK.shared.features.state == .ready
      }

      let identity = try decodeJSONObject(try await invoke(bridge, "getIdentity", ["session": session]))
      XCTAssertEqual(identity["distinctId"] as? String, customer)
      XCTAssertEqual(identity["isIdentified"] as? Bool, true)

      let proAccess = try decodeJSONObject(try await invoke(bridge, "hasFeature", [
        "session": session,
        "featureId": "pro",
        "options": try json(["requiredBalance": 1, "refresh": false]),
      ]))
      XCTAssertEqual(proAccess["featureId"] as? String, "pro")
      XCTAssertEqual(proAccess["allowed"] as? Bool, true)
      XCTAssertEqual(proAccess["isMetered"] as? Bool, false)
      XCTAssertEqual(proAccess["unlimited"] as? Bool, false)
      XCTAssertTrue(proAccess["balance"] is NSNull)

      let creditsBefore = try decodeJSONObject(try await invoke(bridge, "hasFeature", [
        "session": session,
        "featureId": "credits",
        "options": try json(["requiredBalance": 4, "refresh": true]),
      ]))
      XCTAssertEqual(creditsBefore["featureId"] as? String, "credits")
      XCTAssertEqual(creditsBefore["allowed"] as? Bool, true)
      XCTAssertEqual(creditsBefore["isMetered"] as? Bool, true)
      XCTAssertEqual(creditsBefore["balance"] as? Int, 20)

      let operation = "op-\(UUID().uuidString)"
      let firstSpend = try decodeJSONObject(try await invoke(bridge, "spendFeature", [
        "session": session,
        "featureId": "credits",
        "options": try json(["amount": 4, "operation": operation]),
      ]))
      XCTAssertEqual(firstSpend["featureId"] as? String, "credits")
      XCTAssertEqual(firstSpend["operation"] as? String, operation)
      XCTAssertEqual(firstSpend["amount"] as? Int, 4)
      XCTAssertEqual(firstSpend["spent"] as? Bool, true)
      XCTAssertEqual(firstSpend["balance"] as? Int, 16)
      XCTAssertEqual(firstSpend["unlimited"] as? Bool, false)
      XCTAssertTrue(firstSpend["reason"] is NSNull)

      let replaySpend = try decodeJSONObject(try await invoke(bridge, "spendFeature", [
        "session": session,
        "featureId": "credits",
        "options": try json(["amount": 4, "operation": operation]),
      ]))
      XCTAssertEqual(replaySpend["spent"] as? Bool, true)
      XCTAssertEqual(replaySpend["balance"] as? Int, 16)

      let deniedSpend = try decodeJSONObject(try await invoke(bridge, "spendFeature", [
        "session": session,
        "featureId": "credits",
        "options": try json(["amount": 999, "operation": "op-deny-\(UUID().uuidString)"]),
      ]))
      XCTAssertEqual(deniedSpend["spent"] as? Bool, false)
      XCTAssertEqual(deniedSpend["reason"] as? String, "not_enough")
      XCTAssertEqual(deniedSpend["balance"] as? Int, 16)

      let refreshed = try decodeJSONObject(try await invoke(bridge, "refreshFeatures", ["session": session]))
      let refreshedAll = try XCTUnwrap(refreshed["all"] as? [String: [String: Any]])
      XCTAssertEqual(refreshedAll["credits"]?["balance"] as? Int, 16)
      XCTAssertEqual(refreshedAll["pro"]?["allowed"] as? Bool, true)

      _ = try await invoke(bridge, "trigger", [
        "session": session,
        "event": "unreal_sync_probe",
        "properties": try json(["probeNumber": 42, "probeText": "sync-v011", "probeBoolean": true]),
      ])
      try await wait("Triggered event must flush to /v1/events") {
        _ = try? await NuxieSDK.shared.flushEventsForTesting()
        let status = try await fixture.status(apiKey)
        let events = status["events"] as? [[String: Any]] ?? []
        return events.contains {
          ($0["event"] as? String) == "unreal_sync_probe" && ($0["distinct_id"] as? String) == customer
        }
      }

      let navigated = try decodeJSONObject(try await invoke(bridge, "navigate", [
        "session": session,
        "url": "https://nuxie.ai/paywall",
      ]))
      XCTAssertEqual(navigated["handled"] as? Bool, false)

      let resetResult = try decodeJSONObject(try await invoke(bridge, "reset", ["session": session]))
      let resetIdentity = try XCTUnwrap(resetResult["identity"] as? [String: Any])
      XCTAssertEqual(resetIdentity["isIdentified"] as? Bool, false)
      XCTAssertNotEqual(resetIdentity["distinctId"] as? String, customer)

      observation["creditsBalanceAfterSpend"] = 16
      observation["emittedFeatureSnapshots"] = emitted.filter { ($0["name"] as? String) == "features" }.count

      _ = try await invoke(bridge, "shutdown", ["session": session])
      XCTAssertFalse(NuxieSDK.shared.isSetup)
      _ = try await fixture.post("/sync-test/finish", [
        "apiKey": apiKey,
        "teardownCompleted": !NuxieSDK.shared.isSetup,
        "observation": observation,
        "failure": NSNull(),
      ])
    } catch {
      _ = try? await invoke(bridge, "shutdown", ["session": session])
      _ = try? await fixture.post("/sync-test/finish", [
        "apiKey": apiKey,
        "teardownCompleted": !NuxieSDK.shared.isSetup,
        "observation": observation,
        "failure": String(describing: error),
      ])
      throw error
    }
  }

  private func invoke(_ bridge: NuxieUnrealRuntime, _ method: String, _ arguments: [String: Any]) async throws -> Any? {
    try await withCheckedThrowingContinuation { continuation in
      bridge.invoke(method, arguments: arguments, resolve: { value in
        continuation.resume(returning: value)
      }, reject: { code, message, _ in
        continuation.resume(throwing: NSError(domain: code, code: 1,
          userInfo: [NSLocalizedDescriptionKey: message]))
      })
    }
  }

  private func json(_ value: Any) throws -> String {
    String(decoding: try JSONSerialization.data(withJSONObject: value, options: [.sortedKeys]), as: UTF8.self)
  }

  private func decodeJSONObject(_ value: Any?) throws -> [String: Any] {
    let text = try XCTUnwrap(value as? String)
    let data = try XCTUnwrap(text.data(using: .utf8))
    return try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
  }

  private func wait(_ label: String, _ condition: () async throws -> Bool) async throws {
    let deadline = Date().addingTimeInterval(20)
    var satisfied = try await condition()
    while !satisfied && Date() < deadline {
      try await Task.sleep(nanoseconds: 50_000_000)
      satisfied = try await condition()
    }
    XCTAssertTrue(satisfied, label)
    if !satisfied {
      throw NSError(domain: "NativeSyncTests", code: 1, userInfo: [NSLocalizedDescriptionKey: label])
    }
  }
}

@MainActor
private struct NativeSyncFixtureClient {
  let endpoint: URL

  init() throws {
    guard let value = ProcessInfo.processInfo.environment["NUXIE_NATIVE_SYNC_FIXTURE_ENDPOINT"],
          let endpoint = URL(string: value), endpoint.scheme == "http",
          endpoint.host == "127.0.0.1", endpoint.port != nil else {
      throw NSError(domain: "NativeSyncTests", code: 1,
        userInfo: [NSLocalizedDescriptionKey: "Run the owning test-ios frontend with its private Sync loopback fixture"])
    }
    self.endpoint = endpoint
  }

  func request(_ path: String, body: [String: Any]? = nil) async throws -> [String: Any] {
    var request = URLRequest(url: try XCTUnwrap(URL(string: path, relativeTo: endpoint)))
    request.timeoutInterval = 5
    if let body {
      request.httpMethod = "POST"
      request.setValue("application/json", forHTTPHeaderField: "Content-Type")
      request.httpBody = try JSONSerialization.data(withJSONObject: body)
    }
    let (data, response) = try await URLSession.shared.data(for: request)
    guard (response as? HTTPURLResponse)?.statusCode == 200 else {
      throw NSError(domain: "NativeSyncTests", code: 1,
        userInfo: [NSLocalizedDescriptionKey: "Fixture HTTP failure: " + String(decoding: data, as: UTF8.self)])
    }
    return try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
  }

  func post(_ path: String, _ body: [String: Any]) async throws -> [String: Any] {
    try await request(path, body: body)
  }

  func status(_ apiKey: String) async throws -> [String: Any] {
    try await request("/sync-test/status?apiKey=" + apiKey)
  }
}
