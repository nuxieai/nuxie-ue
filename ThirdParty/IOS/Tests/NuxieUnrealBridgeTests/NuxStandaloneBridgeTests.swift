import Foundation
import Nux
import XCTest
@testable import NuxieUnrealBridge

final class NuxStandaloneBridgeTests: XCTestCase {
  private static let rfc8032PublicKey = "nuxpub1:11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo="

  private func parseJSON(_ raw: String) throws -> Any {
    let data = try XCTUnwrap(raw.data(using: .utf8))
    return try JSONSerialization.jsonObject(with: data, options: [])
  }

  private func parseJSONObject(_ raw: String) throws -> [String: Any] {
    try XCTUnwrap(try parseJSON(raw) as? [String: Any])
  }

  private func assertBridgeFailureCode(_ expectedCode: String, _ block: () throws -> Void) {
    do {
      try block()
      XCTFail("Expected NuxBridgeFailure('\(expectedCode)')")
    } catch {
      let (code, _) = UnrealNuxStandaloneBridge.errorCodeAndMessage(error)
      XCTAssertEqual(code, expectedCode)
    }
  }

  private func nestedListWire(depth: Int) -> [String: Any] {
    var current: [String: Any] = ["t": "null"]
    for _ in 0..<depth {
      current = ["t": "list", "v": [current]]
    }
    return current
  }

  func testOutboxPreservesStandaloneEventsAndRepliesAcrossCloudShutdown() {
    let box = NuxieOutbox()
    XCTAssertTrue(box.admit("cloud-req", method: "trigger"))
    XCTAssertTrue(box.admit("nux-req", method: "nuxPreload"))
    XCTAssertTrue(box.admit("shutdown-req", method: "shutdown"))
    let standaloneEvent = "{\"standalone\":true,\"name\":\"nuxOutcome\",\"payload\":{\"sessionId\":\"s1\",\"kind\":\"exited\"}}"
    XCTAssertTrue(box.offer(standaloneEvent))
    XCTAssertTrue(box.offer("{\"requestId\":\"nux-req\",\"result\":null}"))
    XCTAssertTrue(box.offer("{\"requestId\":\"shutdown-req\",\"result\":null}"))

    let first = box.poll()
    let second = box.poll()
    let third = box.poll()
    XCTAssertEqual(first, "{\"requestId\":\"nux-req\",\"result\":null}")
    XCTAssertEqual(second, "{\"requestId\":\"shutdown-req\",\"result\":null}")
    XCTAssertEqual(third, standaloneEvent)
    XCTAssertFalse(box.offer("{\"requestId\":\"cloud-req\",\"result\":null}"))
  }

  func testStandalonePreloadBypassesCloudSessionGuard() {
    let runtime = NuxieUnrealRuntime()
    let done = expectation(description: "preload rejects with bundleNotFound rather than sessionExpired")
    var rejectedCode: String?
    runtime.invoke(
      "nuxPreload",
      arguments: ["sourceJson": "{\"kind\":\"app_bundle\",\"name\":\"nonexistent_standalone_bundle\"}"],
      resolve: { _ in XCTFail("Expected missing bundle error"); done.fulfill() },
      reject: { code, _, _ in
        rejectedCode = code
        done.fulfill()
      }
    )
    wait(for: [done], timeout: 5.0)
    XCTAssertEqual(rejectedCode, "bundleNotFound")
  }

  func testOutboxPurgesCanceledStoreAndAwaitedExternOnOutcomeWhileKeepingSends() {
    let box = NuxieOutbox()
    let storeReq = "{\"standalone\":true,\"name\":\"nuxStoreRequest\",\"payload\":{\"requestId\":\"st-1\",\"sessionId\":\"s1\",\"operation\":\"purchase\"}}"
    let awaitedExtern = "{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ex-1\",\"sessionId\":\"s1\",\"kind\":\"source\",\"awaited\":true}}"
    let sendExtern = "{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ex-2\",\"sessionId\":\"s1\",\"kind\":\"send\",\"awaited\":false}}"
    let otherStoreReq = "{\"standalone\":true,\"name\":\"nuxStoreRequest\",\"payload\":{\"requestId\":\"st-2\",\"sessionId\":\"s2\",\"operation\":\"purchase\"}}"
    let outcome = "{\"standalone\":true,\"name\":\"nuxOutcome\",\"payload\":{\"sessionId\":\"s1\",\"kind\":\"dismissed\"}}"

    XCTAssertTrue(box.offer(storeReq))
    XCTAssertTrue(box.offer(awaitedExtern))
    XCTAssertTrue(box.offer(sendExtern))
    XCTAssertTrue(box.offer(otherStoreReq))
    XCTAssertTrue(box.offer(outcome))

    let lateStoreReq = "{\"standalone\":true,\"name\":\"nuxStoreRequest\",\"payload\":{\"requestId\":\"st-late\",\"sessionId\":\"s1\",\"operation\":\"purchase\"}}"
    let lateAwaited = "{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ex-late-src\",\"sessionId\":\"s1\",\"kind\":\"source\",\"awaited\":true}}"
    let lateSend = "{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ex-late-send\",\"sessionId\":\"s1\",\"kind\":\"send\",\"awaited\":false}}"
    XCTAssertTrue(box.offer(lateStoreReq))
    XCTAssertTrue(box.offer(lateAwaited))
    XCTAssertTrue(box.offer(lateSend))

    var drained: [String] = []
    while let msg = box.poll() {
      drained.append(msg)
    }
    XCTAssertFalse(drained.contains(storeReq))
    XCTAssertFalse(drained.contains(awaitedExtern))
    XCTAssertFalse(drained.contains(lateStoreReq))
    XCTAssertFalse(drained.contains(lateAwaited))
    XCTAssertTrue(drained.contains(sendExtern))
    XCTAssertTrue(drained.contains(lateSend))
    XCTAssertTrue(drained.contains(otherStoreReq))
    XCTAssertTrue(drained.contains(outcome))
    XCTAssertEqual(drained.first, outcome)
  }

  func testOutboxKeepsStandaloneCompletionsOutOfCloudCheckoutSlots() {
    let box = NuxieOutbox()
    for i in 0..<64 {
      XCTAssertTrue(box.admit("cloud-\(i)", method: "trigger"))
      XCTAssertTrue(box.admit("nux-ext-\(i)", method: "completeNuxExternCall"))
    }
    XCTAssertTrue(box.admit("purchase-done", method: "completePurchase"))
    XCTAssertTrue(box.admit("restore-done", method: "completeRestore"))
  }

  // MARK: - Canonical Wire Conformance (nux-bridge-conformance.json)

  func testWireConformanceSourcesAndTrustPolicies() throws {
    let validSources: [[String: Any]] = [
      ["kind": "app_bundle", "name": "intro.nux"],
      [
        "kind": "archive",
        "path": "/var/mobile/nux/intro.nux",
        "trust": [
          "kind": "signed",
          "publicKeys": [["key": Self.rfc8032PublicKey]],
          "bundleId": "com.example.onboarding",
        ],
      ],
      [
        "kind": "directory",
        "path": "/var/mobile/nux/intro",
        "trust": ["kind": "development"],
      ],
      [
        "kind": "remote",
        "url": "https://cdn.example.com/bundles/intro.nux",
        "trust": [
          "kind": "signed",
          "publicKeys": [["id": "rfc8032-v1", "key": Self.rfc8032PublicKey]],
          "bundleId": "com.example.onboarding",
          "minimumVersion": 2,
          "enforceExpiration": true,
          "clockSkewToleranceMs": 300_000,
          "enforceMonotonicVersion": true,
          "antiRollbackTrustDomain": "com.example.prod.v1",
          "watermarkStoragePath": "/tmp/nux/anti-rollback.json",
        ],
        "cachePolicy": "cache_first_then_refresh",
      ],
      [
        "kind": "remote",
        "url": "https://cdn.example.com/bundles/preview.nux",
        "trust": ["kind": "unsigned_remote_unsafe"],
        "cachePolicy": "network_first_with_fallback",
      ],
      [
        "kind": "remote",
        "url": "http://127.0.0.1:4173/intro.nux",
        "trust": ["kind": "development", "allowLoopbackHttp": true],
        "cachePolicy": "cache_only",
      ],
    ]
    for source in validSources {
      _ = try NuxBridgeWire.parseBundle(source)
    }

    // Verify antiRollbackTrustDomain & signed policy parameters are preserved verbatim.
    let signedPolicy = try NuxBridgeWire.parseTrustPolicy([
      "kind": "signed",
      "publicKeys": [["id": "rfc8032-v1", "key": Self.rfc8032PublicKey]],
      "bundleId": "com.example.onboarding",
      "minimumVersion": 2,
      "enforceExpiration": true,
      "clockSkewToleranceMs": 300_000,
      "enforceMonotonicVersion": true,
      "antiRollbackTrustDomain": "com.example.prod.v1",
      "watermarkStoragePath": "/tmp/nux/anti-rollback.json",
    ])
    if case .signed(let keys, let bundleId, let minVer, let enforceExp, let skew, let antiRollback) = signedPolicy {
      XCTAssertEqual(keys.count, 1)
      XCTAssertEqual(keys[0].id, "rfc8032-v1")
      XCTAssertEqual(bundleId, "com.example.onboarding")
      XCTAssertEqual(minVer, 2)
      XCTAssertTrue(enforceExp)
      XCTAssertEqual(skew, 300.0, accuracy: 0.001)
      XCTAssertEqual(antiRollback?.trustDomain, "com.example.prod.v1")
      XCTAssertEqual(antiRollback?.storageURL?.path, "/tmp/nux/anti-rollback.json")
    } else {
      XCTFail("Expected signed trust policy")
    }

    let invalidSources: [([String: Any], String)] = [
      (["name": "intro.nux"], "invalidArgument"),
      (["kind": "data", "bytes": "UEsDBAoAAAAAAA=="], "invalidArgument"),
      (["kind": "app_bundle", "name": ""], "invalidArgument"),
      (["kind": "directory", "path": "", "trust": ["kind": "development"]], "invalidArgument"),
      (["kind": "archive", "path": "/tmp/intro.nux"], "invalidTrustPolicy"),
      ([
        "kind": "remote",
        "url": "",
        "trust": ["kind": "signed", "publicKeys": [["key": Self.rfc8032PublicKey]], "bundleId": "com.example.onboarding"],
      ], "invalidURL"),
      ([
        "kind": "remote",
        "url": "http://127.0.0.1:4173/intro.nux",
        "trust": ["kind": "development", "allowLoopbackHttp": false],
        "cachePolicy": "cache_first_then_refresh",
      ], "invalidURL"),
    ]
    for (wire, expectedCode) in invalidSources {
      assertBridgeFailureCode(expectedCode) {
        _ = try NuxBridgeWire.parseBundle(wire)
      }
    }

    let invalidTrustPolicies: [([String: Any], String)] = [
      ([:], "invalidTrustPolicy"),
      (["kind": "allow_anything"], "invalidTrustPolicy"),
      (["kind": "signed", "publicKeys": [], "bundleId": "com.example.app"], "invalidTrustPolicy"),
      (["kind": "signed", "publicKeys": [["id": "bad", "key": "not-a-valid-ed25519-key"]], "bundleId": "com.example.app"], "invalidPublicKey"),
      (["kind": "signed", "publicKeys": [["key": Self.rfc8032PublicKey]], "bundleId": "   "], "invalidTrustPolicy"),
      (["kind": "signed", "publicKeys": [["key": Self.rfc8032PublicKey]], "bundleId": "com.example.app", "minimumVersion": 0], "invalidTrustPolicy"),
      ([
        "kind": "signed",
        "publicKeys": [["key": Self.rfc8032PublicKey]],
        "bundleId": "com.example.app",
        "enforceMonotonicVersion": true,
        "antiRollbackTrustDomain": 12345,
      ], "invalidTrustPolicy"),
    ]
    for (wire, expectedCode) in invalidTrustPolicies {
      assertBridgeFailureCode(expectedCode) {
        _ = try NuxBridgeWire.parseTrustPolicy(wire)
      }
    }
  }

  func testWireConformanceEnums() throws {
    XCTAssertEqual(try NuxBridgeWire.parseCachePolicy("cache_first_then_refresh"), .cacheFirstThenRefresh)
    XCTAssertEqual(try NuxBridgeWire.parseCachePolicy("network_first_with_fallback"), .networkFirstWithFallback)
    XCTAssertEqual(try NuxBridgeWire.parseCachePolicy("cache_only"), .cacheOnly)
    for bad in ["", "cacheFirstThenRefresh", "no_cache"] {
      assertBridgeFailureCode("invalidArgument") { _ = try NuxBridgeWire.parseCachePolicy(bad) }
    }

    XCTAssertEqual(try NuxBridgeWire.parsePresentationMode("automatic"), .automatic)
    XCTAssertEqual(try NuxBridgeWire.parsePresentationMode("inline_only"), .inlineOnly)
    XCTAssertEqual(try NuxBridgeWire.parsePresentationMode("native_modals"), .nativeModals)
    for bad in ["", "inlineOnly", "fullscreen"] {
      assertBridgeFailureCode("invalidArgument") { _ = try NuxBridgeWire.parsePresentationMode(bad) }
    }

    XCTAssertEqual(try NuxBridgeWire.parseColorScheme("system"), .system)
    XCTAssertEqual(try NuxBridgeWire.parseColorScheme("light"), .light)
    XCTAssertEqual(try NuxBridgeWire.parseColorScheme("dark"), .dark)
    for bad in ["", "DARK", "auto"] {
      assertBridgeFailureCode("invalidArgument") { _ = try NuxBridgeWire.parseColorScheme(bad) }
    }
  }

  func testWireConformanceNuxValuesValidAndInvalid() throws {
    let validVectors: [(String, NuxValue)] = [
      ("{\"t\":\"null\"}", .null),
      ("{\"t\":\"bool\",\"v\":true}", .bool(true)),
      ("{\"t\":\"bool\",\"v\":false}", .bool(false)),
      ("{\"t\":\"number\",\"v\":0}", .number(0)),
      ("{\"t\":\"number\",\"v\":42}", .number(42)),
      ("{\"t\":\"number\",\"v\":-17}", .number(-17)),
      ("{\"t\":\"number\",\"v\":3.14159}", .number(3.14159)),
      ("{\"t\":\"number\",\"v\":-0.25}", .number(-0.25)),
      ("{\"t\":\"string\",\"v\":\"\"}", .string("")),
      ("{\"t\":\"string\",\"v\":\"Hello Nuxie 🌍\"}", .string("Hello Nuxie 🌍")),
      ("{\"t\":\"duration_ms\",\"v\":5000}", .durationMilliseconds(5000)),
      ("{\"t\":\"duration_ms\",\"v\":-250}", .durationMilliseconds(-250)),
      ("{\"t\":\"moment_ms\",\"v\":1735689600000}", .momentMilliseconds(1_735_689_600_000)),
      (
        "{\"t\":\"list\",\"v\":[{\"t\":\"number\",\"v\":1},{\"t\":\"string\",\"v\":\"two\"},{\"t\":\"bool\",\"v\":true},{\"t\":\"null\"}]}",
        .list([.number(1), .string("two"), .bool(true), .null])
      ),
      (
        "{\"t\":\"record\",\"v\":{\"enabled\":{\"t\":\"bool\",\"v\":true},\"count\":{\"t\":\"number\",\"v\":3},\"label\":{\"t\":\"string\",\"v\":\"pro\"}}}",
        .record(["enabled": .bool(true), "count": .number(3), "label": .string("pro")])
      ),
      (
        "{\"t\":\"record\",\"v\":{\"user\":{\"t\":\"record\",\"v\":{\"id\":{\"t\":\"string\",\"v\":\"usr_42\"},\"scores\":{\"t\":\"list\",\"v\":[{\"t\":\"number\",\"v\":-10},{\"t\":\"number\",\"v\":99.5}]},\"joinedAt\":{\"t\":\"moment_ms\",\"v\":1735689600000}}},\"retryAfter\":{\"t\":\"duration_ms\",\"v\":1500}}}",
        .record([
          "user": .record([
            "id": .string("usr_42"),
            "scores": .list([.number(-10), .number(99.5)]),
            "joinedAt": .momentMilliseconds(1_735_689_600_000),
          ]),
          "retryAfter": .durationMilliseconds(1500),
        ])
      ),
    ]
    for (raw, expected) in validVectors {
      let decoded = try NuxBridgeWire.parseValue(try parseJSON(raw))
      XCTAssertEqual(decoded, expected)
      let encoded = NuxBridgeWire.encodeValue(decoded)
      let roundTripped = try NuxBridgeWire.parseValue(encoded)
      XCTAssertEqual(roundTripped, expected)
    }

    let invalidRawVectors = [
      "{\"v\":1}",
      "{\"t\":\"bytes\",\"v\":\"AAAA\"}",
      "{\"t\":\"number\",\"v\":true}",
      "{\"t\":\"duration_ms\",\"v\":true}",
      "{\"t\":\"moment_ms\",\"v\":false}",
      "{\"t\":\"bool\",\"v\":1}",
      "{\"t\":\"string\",\"v\":42}",
      "{\"t\":\"list\",\"v\":\"not-a-list\"}",
      "{\"t\":\"record\",\"v\":[]}",
    ]
    for raw in invalidRawVectors {
      assertBridgeFailureCode("invalidValue") {
        _ = try NuxBridgeWire.parseValue(try parseJSON(raw))
      }
    }
    assertBridgeFailureCode("invalidValue") {
      _ = try NuxBridgeWire.parseValue(nestedListWire(depth: 33), maxDepth: 32)
    }
    assertBridgeFailureCode("invalidValue") {
      _ = try NuxBridgeWire.parseValue(nestedListWire(depth: 65))
    }
  }

  func testWireConformanceExternStoreOutcomesAndEventEnvelopes() throws {
    XCTAssertEqual(try NuxBridgeWire.parseExternResult(json: "{\"kind\":\"ok\"}"), .ok(nil))
    XCTAssertEqual(
      try NuxBridgeWire.parseExternResult(json: "{\"kind\":\"ok\",\"value\":{\"t\":\"string\",\"v\":\"ready\"}}"),
      .ok(.string("ready"))
    )
    XCTAssertEqual(
      try NuxBridgeWire.parseExternResult(json: "{\"kind\":\"fields\",\"fields\":[{\"t\":\"string\",\"v\":\"alice\"},{\"t\":\"number\",\"v\":3}]}"),
      .fields([.string("alice"), .number(3)])
    )
    for (code, expected): (String, NuxFailureCode) in [
      ("offline", .offline),
      ("timeout", .timeout),
      ("refused", .refused),
      ("shape", .shape),
      ("error", .error),
    ] {
      let parsed = try NuxBridgeWire.parseExternResult(
        json: "{\"kind\":\"failure\",\"code\":\"\(code)\",\"reason\":\"r\",\"message\":\"m\"}"
      )
      XCTAssertEqual(parsed, .failure(code: expected, reason: "r", message: "m"))
    }
    for badExtern in [
      "{\"kind\":\"unexpected\"}",
      "{\"kind\":\"ok\",\"value\":{\"t\":\"number\",\"v\":true}}",
      "{\"kind\":\"fields\"}",
    ] {
      assertBridgeFailureCode("invalidValue") {
        _ = try NuxBridgeWire.parseExternResult(json: badExtern)
      }
    }

    // Store product vectors (all 3 offer kinds, minimal one-time, not found, errors).
    for (offerKind, expected): (String, NuxStoreOfferKind) in [
      ("free_trial", .freeTrial),
      ("pay_as_you_go", .payAsYouGo),
      ("pay_up_front", .payUpFront),
    ] {
      let json = "{\"found\":true,\"product\":{\"id\":\"pro\",\"title\":\"Pro\",\"price\":\"$9.99\",\"period\":\"month\",\"perMonth\":\"$9.99\",\"owned\":true,\"offer\":{\"kind\":\"\(offerKind)\",\"price\":\"$0.00\",\"period\":\"day\",\"units\":7,\"periods\":1,\"eligible\":true}}}"
      let product = try XCTUnwrap(try NuxBridgeWire.parseStoreProductResponse(json: json).get())
      XCTAssertEqual(product.offer?.kind, expected)
    }
    let minimalProduct = try XCTUnwrap(try NuxBridgeWire.parseStoreProductResponse(
      json: "{\"found\":true,\"product\":{\"id\":\"lifetime_unlock\",\"title\":\"Lifetime\",\"price\":\"$99.99\",\"period\":\"\",\"owned\":false}}"
    ).get())
    XCTAssertEqual(minimalProduct.id, "lifetime_unlock")
    XCTAssertNil(minimalProduct.offer)
    XCTAssertNil(try NuxBridgeWire.parseStoreProductResponse(json: "{\"found\":false}").get())

    for (code, expected): (String, NuxStoreError) in [
      ("offline", .offline),
      ("timeout", .timeout),
      ("other", .other("Store unavailable.")),
    ] {
      let result = try NuxBridgeWire.parseStoreProductResponse(
        json: "{\"errorCode\":\"\(code)\",\"errorMessage\":\"Store unavailable.\"}"
      )
      if case .failure(let err) = result {
        XCTAssertEqual(err as? NuxStoreError, expected)
      } else {
        XCTFail("Expected store error \(code)")
      }
    }

    XCTAssertEqual(try NuxBridgeWire.parseStoreHasResponse(json: "{\"owned\":true}").get(), true)
    XCTAssertEqual(try NuxBridgeWire.parseStoreHasResponse(json: "{\"owned\":false}").get(), false)
    for code in ["offline", "timeout", "other"] {
      let result = try NuxBridgeWire.parseStoreHasResponse(
        json: "{\"errorCode\":\"\(code)\",\"errorMessage\":\"Lookup failed.\"}"
      )
      if case .success = result { XCTFail("Expected store has failure for \(code)") }
    }

    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("completed"), .completed)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("canceled"), .canceled)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("failed"), .failed)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("pending"), .pending)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("cancelled"), .failed)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus("deferred"), .failed)
    XCTAssertEqual(NuxBridgeWire.parseStorePurchaseStatus(""), .failed)

    // Event envelopes
    let sendEnvelope = try parseJSONObject(try NuxBridgeEvent.externCall(
      sessionId: "sess-1",
      requestId: "req-send-1",
      kind: "send",
      library: "acme/analytics",
      name: "track",
      awaited: false,
      arguments: ["step": .number(1), "screen": .string("welcome")],
      expiresAtMs: nil,
      handlerGeneration: nil
    ).envelopeJSONString())
    XCTAssertEqual(sendEnvelope["standalone"] as? Bool, true)
    XCTAssertEqual(sendEnvelope["name"] as? String, "nuxExternCall")

    let storeEnvelope = try parseJSONObject(try NuxBridgeEvent.storeRestore(
      sessionId: "sess-1",
      requestId: "req-store-4",
      expiresAtMs: 1_735_689_720_000,
      handlerGeneration: nil
    ).envelopeJSONString())
    XCTAssertEqual(storeEnvelope["standalone"] as? Bool, true)
    XCTAssertEqual(storeEnvelope["name"] as? String, "nuxStoreRequest")
    XCTAssertEqual((storeEnvelope["payload"] as? [String: Any])?["operation"] as? String, "restore")

    let failedOutcomeEnvelope = try parseJSONObject(try NuxBridgeEvent.outcome(
      sessionId: "sess-3",
      outcome: .failed(.invalidSignature("Detached Ed25519 signature verification failed."))
    ).envelopeJSONString())
    XCTAssertEqual(failedOutcomeEnvelope["standalone"] as? Bool, true)
    XCTAssertEqual(failedOutcomeEnvelope["name"] as? String, "nuxOutcome")
    let failedPayload = try XCTUnwrap(failedOutcomeEnvelope["payload"] as? [String: Any])
    XCTAssertEqual(failedPayload["kind"] as? String, "failed")
    XCTAssertEqual(failedPayload["errorCode"] as? String, "invalidSignature")

    let sizeEnvelope = try parseJSONObject(try NuxBridgeEvent.intrinsicSize(
      sessionId: "sess-inline-1",
      width: 390.0,
      height: 420.0
    ).envelopeJSONString())
    XCTAssertEqual(sizeEnvelope["standalone"] as? Bool, true)
    XCTAssertEqual(sizeEnvelope["name"] as? String, "nuxIntrinsicSize")
  }

  @MainActor
  func testUnrealAdapterRejectsInlineOnlyAndPresentTimeoutCancel() async {
    let adapter = UnrealNuxStandaloneBridge { _ in true }

    do {
      try await adapter.present(
        startPayloadJson: "{\"sessionId\":\"sess-inline\",\"source\":{\"kind\":\"app_bundle\",\"name\":\"intro.nux\"},\"presentationMode\":\"inline_only\"}"
      )
      XCTFail("Expected unsupportedOperation for inline_only")
    } catch {
      XCTAssertEqual(UnrealNuxStandaloneBridge.errorCodeAndMessage(error).0, "unsupportedOperation")
    }

    await adapter.dismiss(sessionId: "sess-timeout", reason: "present_timeout")
    do {
      try await adapter.present(
        startPayloadJson: "{\"sessionId\":\"sess-timeout\",\"source\":{\"kind\":\"app_bundle\",\"name\":\"intro.nux\"}}"
      )
      XCTFail("Expected operationTimeout when dismissed before present")
    } catch {
      XCTAssertEqual(UnrealNuxStandaloneBridge.errorCodeAndMessage(error).0, "operationTimeout")
    }

    adapter.cancelAll(reason: "runtime_detached")
  }
}
