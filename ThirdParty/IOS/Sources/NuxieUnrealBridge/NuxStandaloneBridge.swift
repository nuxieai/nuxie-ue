import Foundation
import Nux

/// Thin Unreal Engine iOS adapter delegating zero-cloud standalone Nux lifecycle
/// and wire codecs to the shared `NuxStandaloneBridgeCore`.
internal final class UnrealNuxStandaloneBridge: @unchecked Sendable {
  private let core: NuxStandaloneBridgeCore

  init(emitJSON: @escaping @Sendable (String) -> Bool) {
    let options = NuxStandaloneBridgeOptions(
      bridgeLabel: "Unreal",
      sinkRejectedReason: "outbox_full",
      sinkRejectedMessage: "Unreal standalone outbox could not enqueue extern call."
    )
    self.core = NuxStandaloneBridgeCore(
      eventSink: { event in
        guard let json = try? event.envelopeJSONString() else {
          return false
        }
        return emitJSON(json)
      },
      options: options
    )
  }

  func preload(sourceJson: String) async throws {
    try await core.preload(sourceJson: sourceJson)
  }

  @MainActor
  func present(startPayloadJson: String) async throws {
    try await core.presentAsync(
      startPayloadJson: startPayloadJson,
      waitForPendingTransitions: true
    )
  }

  @MainActor
  func updateResources(sessionId: String, resourcesJson: String) throws {
    try core.updateResources(sessionId: sessionId, resourcesJson: resourcesJson)
  }

  @MainActor
  func setColorScheme(sessionId: String, colorScheme: String) throws {
    try core.setColorScheme(sessionId: sessionId, colorScheme: colorScheme)
  }

  @MainActor
  func updateHandlers(sessionId: String, handlersJson: String) throws {
    try core.updateHandlers(sessionId: sessionId, handlersJson: handlersJson)
  }

  @MainActor
  func dismiss(sessionId: String, reason: String?) async {
    await core.dismiss(sessionId: sessionId, reason: reason)
  }

  func completeExternCall(requestId: String, resultJson: String) {
    core.completeExternCall(requestId: requestId, resultJson: resultJson)
  }

  func completeStoreProduct(requestId: String, responseJson: String) {
    core.completeStoreProduct(requestId: requestId, responseJson: responseJson)
  }

  func completeStoreHas(requestId: String, responseJson: String) {
    core.completeStoreHas(requestId: requestId, responseJson: responseJson)
  }

  func completeStoreStatus(requestId: String, status: String) {
    core.completeStoreStatus(requestId: requestId, status: status)
  }

  @MainActor
  func cancelAll(reason: String) {
    core.cancelAll(reason: reason)
  }

  static func errorCodeAndMessage(_ error: Error) -> (String, String) {
    NuxBridgeWire.errorCodeAndMessage(error)
  }
}
