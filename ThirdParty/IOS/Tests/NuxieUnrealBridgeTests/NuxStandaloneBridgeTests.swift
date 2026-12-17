import XCTest
@testable import NuxieUnrealBridge

final class NuxStandaloneBridgeTests: XCTestCase {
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
}
