#include "NuxieTransportRouter.h"
#include "Containers/Ticker.h"

namespace {
struct FRouterState
{
  TUniquePtr<INuxieNativeTransport> Transport;
  FTSTicker::FDelegateHandle Ticker;
#if WITH_DEV_AUTOMATION_TESTS
  TFunction<TUniquePtr<INuxieNativeTransport>()> TestTransport;
#endif

  void* CloudToken = nullptr;
  FNuxieTransportRouter::FReplyHandler CloudReply;
  FNuxieTransportRouter::FEventHandler CloudEvent;
  FNuxieTransportRouter::FInvalidHandler CloudInvalid;
  TMap<FString, void*> CloudRequests;

  void* StandaloneToken = nullptr;
  FNuxieTransportRouter::FReplyHandler StandaloneReply;
  FNuxieTransportRouter::FStandaloneEventHandler StandaloneEvent;
  TMap<FString, void*> StandaloneRequests;

  void* PreConfigToken = nullptr;
  FNuxieTransportRouter::FReplyHandler PreConfigReply;
  TMap<FString, void*> PreConfigRequests;

  bool HasConsumers() const { return CloudToken != nullptr || StandaloneToken != nullptr || PreConfigToken != nullptr; }

  INuxieNativeTransport* EnsureTransport()
  {
    if (!Transport)
    {
#if WITH_DEV_AUTOMATION_TESTS
      if (TestTransport)
      {
        Transport = TestTransport();
      }
      else
#endif
      {
        Transport = CreateNuxieNativeTransport();
      }
    }
    return Transport.Get();
  }

  void EnsureTicker()
  {
    if (Ticker.IsValid() || !HasConsumers()) return;
    Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) {
      return Pump();
    }));
  }

  void MaybeStop()
  {
    if (HasConsumers()) return;
    if (Ticker.IsValid())
    {
      FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
      Ticker.Reset();
    }
    CloudRequests.Empty();
    StandaloneRequests.Empty();
    PreConfigRequests.Empty();
    Transport.Reset();
  }

  static FRouterState& Get()
  {
    static FRouterState Instance;
    return Instance;
  }

  static NuxieWire::FObject ChildObject(const NuxieWire::FObject& Object, const FString& Key)
  {
    const NuxieWire::FObject* Value = nullptr;
    return Object && Object->TryGetObjectField(Key, Value) ? *Value : nullptr;
  }

  static bool Pump()
  {
    check(IsInGameThread());
    auto& State = Get();
    if (!State.HasConsumers() || !State.Transport)
    {
      State.MaybeStop();
      return false;
    }
    FString Message;
    for (int32 Count = 0; Count < 256 && State.Transport && State.Transport->Poll(Message); ++Count)
    {
      auto Envelope = NuxieWire::Object(Message);
      if (!Envelope)
      {
        if (State.CloudToken && State.CloudInvalid)
        {
          State.CloudInvalid(NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("The native bridge returned an invalid response.")));
        }
        continue;
      }

      FString Id;
      if (Envelope->TryGetStringField(TEXT("requestId"), Id))
      {
        auto ErrorObj = ChildObject(Envelope, TEXT("error"));
        FString ResultJson;
        auto ValueObj = Envelope->TryGetStringField(TEXT("result"), ResultJson) ? NuxieWire::Object(ResultJson) : nullptr;
        FNuxieError Error = ErrorObj ? NuxieWire::NativeError(ErrorObj) : FNuxieError();

        void* StandaloneOwner = nullptr;
        if (State.StandaloneRequests.RemoveAndCopyValue(Id, StandaloneOwner))
        {
          if (State.StandaloneToken == StandaloneOwner && State.StandaloneReply)
          {
            auto Handler = State.StandaloneReply;
            Handler(Id, ValueObj, MoveTemp(Error));
          }
          continue;
        }

        void* CloudOwner = nullptr;
        if (State.CloudRequests.RemoveAndCopyValue(Id, CloudOwner))
        {
          if (State.CloudToken == CloudOwner && State.CloudReply)
          {
            auto Handler = State.CloudReply;
            Handler(Id, ValueObj, MoveTemp(Error));
          }
          continue;
        }

        void* PreConfigOwner = nullptr;
        if (State.PreConfigRequests.RemoveAndCopyValue(Id, PreConfigOwner))
        {
          if (State.PreConfigToken == PreConfigOwner && State.PreConfigReply)
          {
            auto Handler = State.PreConfigReply;
            Handler(Id, ValueObj, MoveTemp(Error));
          }
          continue;
        }
        continue;
      }

      bool bStandalone = false;
      if (Envelope->TryGetBoolField(TEXT("standalone"), bStandalone) && bStandalone)
      {
        if (State.StandaloneToken && State.StandaloneEvent)
        {
          auto Handler = State.StandaloneEvent;
          Handler(Envelope, Message);
        }
      }
      else
      {
        if (State.CloudToken && State.CloudEvent)
        {
          auto Handler = State.CloudEvent;
          Handler(Envelope);
        }
      }
    }
    if (!State.HasConsumers())
    {
      State.MaybeStop();
      return false;
    }
    return true;
  }
};
} // namespace

bool FNuxieTransportRouter::NativeAvailable()
{
#if (PLATFORM_IOS || PLATFORM_ANDROID) && !UE_SERVER
  return true;
#elif WITH_DEV_AUTOMATION_TESTS
  return static_cast<bool>(FRouterState::Get().TestTransport);
#else
  return false;
#endif
}

bool FNuxieTransportRouter::HasActiveConsumers()
{
  check(IsInGameThread());
  return FRouterState::Get().HasConsumers();
}

int32 FNuxieTransportRouter::BridgeVersion()
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  auto* Transport = State.EnsureTransport();
  const int32 Version = Transport ? Transport->ContractVersion() : 0;
  State.MaybeStop();
  return Version;
}

#if WITH_DEV_AUTOMATION_TESTS
void FNuxieTransportRouter::SetTestTransport(TFunction<TUniquePtr<INuxieNativeTransport>()> Factory)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  State.TestTransport = MoveTemp(Factory);
  if (!State.HasConsumers())
  {
    State.Transport.Reset();
  }
}
#endif

void FNuxieTransportRouter::AttachCloud(void* Token, FReplyHandler OnReply, FEventHandler OnEvent, FInvalidHandler OnInvalid)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  State.EnsureTransport();
  State.CloudToken = Token;
  State.CloudReply = MoveTemp(OnReply);
  State.CloudEvent = MoveTemp(OnEvent);
  State.CloudInvalid = MoveTemp(OnInvalid);
  State.EnsureTicker();
}

void FNuxieTransportRouter::DetachCloud(void* Token)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.CloudToken == Token)
  {
    State.CloudToken = nullptr;
    State.CloudReply = nullptr;
    State.CloudEvent = nullptr;
    State.CloudInvalid = nullptr;
  }
  for (auto It = State.CloudRequests.CreateIterator(); It; ++It)
  {
    if (It.Value() == Token) It.RemoveCurrent();
  }
  State.MaybeStop();
}

bool FNuxieTransportRouter::SubmitCloud(void* Token, const FString& RequestId, const FString& EnvelopeJson)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  auto* Transport = State.EnsureTransport();
  if (!Transport) return false;
  State.CloudRequests.Add(RequestId, Token);
  if (!Transport->Submit(EnvelopeJson))
  {
    State.CloudRequests.Remove(RequestId);
    return false;
  }
  return true;
}

ENuxieStandaloneAttachResult FNuxieTransportRouter::AttachStandalone(void* Token, FReplyHandler OnReply, FStandaloneEventHandler OnEvent)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.StandaloneToken != nullptr && State.StandaloneToken != Token)
  {
    return ENuxieStandaloneAttachResult::AlreadyOwned;
  }
  auto* Transport = State.EnsureTransport();
  if (!Transport || Transport->ContractVersion() != 1)
  {
    State.MaybeStop();
    return ENuxieStandaloneAttachResult::IncompatibleBridge;
  }
  State.StandaloneToken = Token;
  State.StandaloneReply = MoveTemp(OnReply);
  State.StandaloneEvent = MoveTemp(OnEvent);
  State.EnsureTicker();
  return ENuxieStandaloneAttachResult::Attached;
}

void FNuxieTransportRouter::DetachStandalone(void* Token)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.StandaloneToken == Token)
  {
    State.StandaloneToken = nullptr;
    State.StandaloneReply = nullptr;
    State.StandaloneEvent = nullptr;
  }
  for (auto It = State.StandaloneRequests.CreateIterator(); It; ++It)
  {
    if (It.Value() == Token) It.RemoveCurrent();
  }
  State.MaybeStop();
}

bool FNuxieTransportRouter::SubmitStandalone(void* Token, const FString& RequestId, const FString& EnvelopeJson)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.StandaloneToken != Token) return false;
  auto* Transport = State.EnsureTransport();
  if (!Transport) return false;
  State.StandaloneRequests.Add(RequestId, Token);
  if (!Transport->Submit(EnvelopeJson))
  {
    State.StandaloneRequests.Remove(RequestId);
    return false;
  }
  return true;
}

void FNuxieTransportRouter::CancelStandaloneRequest(void* Token, const FString& RequestId)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (void** Owner = State.StandaloneRequests.Find(RequestId); Owner && *Owner == Token)
  {
    State.StandaloneRequests.Remove(RequestId);
  }
}

bool FNuxieTransportRouter::AttachPreConfig(void* Token, FReplyHandler OnReply)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  auto* Transport = State.EnsureTransport();
  if (!Transport || Transport->ContractVersion() != 1)
  {
    State.MaybeStop();
    return false;
  }
  State.PreConfigToken = Token;
  State.PreConfigReply = MoveTemp(OnReply);
  State.EnsureTicker();
  return true;
}

void FNuxieTransportRouter::DetachPreConfig(void* Token)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.PreConfigToken == Token)
  {
    State.PreConfigToken = nullptr;
    State.PreConfigReply = nullptr;
  }
  for (auto It = State.PreConfigRequests.CreateIterator(); It; ++It)
  {
    if (It.Value() == Token) It.RemoveCurrent();
  }
  State.MaybeStop();
}

bool FNuxieTransportRouter::SubmitPreConfig(void* Token, const FString& RequestId, const FString& EnvelopeJson)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  if (State.PreConfigToken != Token) return false;
  auto* Transport = State.EnsureTransport();
  if (!Transport) return false;
  State.PreConfigRequests.Add(RequestId, Token);
  if (!Transport->Submit(EnvelopeJson))
  {
    State.PreConfigRequests.Remove(RequestId);
    return false;
  }
  return true;
}

void FNuxieTransportRouter::HandOffPreConfigToCloud(void* PreConfigToken, void* CloudToken)
{
  check(IsInGameThread());
  auto& State = FRouterState::Get();
  for (auto It = State.PreConfigRequests.CreateIterator(); It; ++It)
  {
    if (It.Value() == PreConfigToken)
    {
      State.CloudRequests.Add(It.Key(), CloudToken);
      It.RemoveCurrent();
    }
  }
  if (State.PreConfigToken == PreConfigToken)
  {
    State.PreConfigToken = nullptr;
    State.PreConfigReply = nullptr;
  }
  State.MaybeStop();
}
