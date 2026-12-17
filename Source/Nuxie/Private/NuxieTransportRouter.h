#pragma once
#include "CoreMinimal.h"
#include "NuxieNativeTransport.h"
#include "NuxieWire.h"

enum class ENuxieStandaloneAttachResult : uint8
{
  Attached,
  AlreadyOwned,
  IncompatibleBridge,
};

/**
 * Process-wide multiplexer over the single native Nuxie outbox so cloud
 * UNuxieSubsystem and zero-cloud standalone UNuxSubsystem never steal each
 * other's messages or replies.
 */
class FNuxieTransportRouter
{
public:
  using FReplyHandler = TFunction<void(const FString&, NuxieWire::FObject, FNuxieError)>;
  using FEventHandler = TFunction<void(const NuxieWire::FObject&)>;
  using FStandaloneEventHandler = TFunction<void(const NuxieWire::FObject&, const FString&)>;
  using FInvalidHandler = TFunction<void(FNuxieError)>;

  static bool NativeAvailable();
  static bool HasActiveConsumers();
  static int32 BridgeVersion();

#if WITH_DEV_AUTOMATION_TESTS
  static void SetTestTransport(TFunction<TUniquePtr<INuxieNativeTransport>()> Factory);
#endif

  static void AttachCloud(void* Token, FReplyHandler OnReply, FEventHandler OnEvent, FInvalidHandler OnInvalid);
  static void DetachCloud(void* Token);
  static bool SubmitCloud(void* Token, const FString& RequestId, const FString& EnvelopeJson);

  static ENuxieStandaloneAttachResult AttachStandalone(void* Token, FReplyHandler OnReply, FStandaloneEventHandler OnEvent);
  static void DetachStandalone(void* Token);
  static bool SubmitStandalone(void* Token, const FString& RequestId, const FString& EnvelopeJson);
  static void CancelStandaloneRequest(void* Token, const FString& RequestId);

  static bool AttachPreConfig(void* Token, FReplyHandler OnReply);
  static void DetachPreConfig(void* Token);
  static bool SubmitPreConfig(void* Token, const FString& RequestId, const FString& EnvelopeJson);
  static void HandOffPreConfigToCloud(void* PreConfigToken, void* CloudToken);
};
