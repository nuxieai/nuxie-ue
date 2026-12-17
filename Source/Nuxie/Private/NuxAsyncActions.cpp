#include "NuxAsyncActions.h"
#include "NuxieSession.h"
#include "NuxieWire.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace {
UNuxSubsystem* ResolveNux(UObject* Context)
{
  if (auto* Instance = Cast<UGameInstance>(Context)) return Instance->GetSubsystem<UNuxSubsystem>();
  if (auto* Subsystem = Cast<UNuxSubsystem>(Context)) return Subsystem;
  UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
  return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UNuxSubsystem>() : nullptr;
}
} // namespace

UNuxPreloadAsyncAction* UNuxPreloadAsyncAction::Preload(UObject* WorldContextObject, const FNuxSource& Source)
{
  auto* Action = NewObject<UNuxPreloadAsyncAction>();
  Action->Context = WorldContextObject;
  Action->Source = Source;
  return Action;
}

void UNuxPreloadAsyncAction::Activate()
{
  if (bActivated) return;
  bActivated = true;
  auto* Client = ResolveNux(Context);
  TWeakObjectPtr<UNuxPreloadAsyncAction> Weak(this);
  if (!Client)
  {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() {
      if (Weak.IsValid())
      {
        Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required.")));
        Weak->SetReadyToDestroy();
      }
    });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Preload(Source, FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(FNuxieError());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxPresentExperienceAsyncAction* UNuxPresentExperienceAsyncAction::PresentExperience(
  UObject* WorldContextObject,
  const FNuxSource& Source,
  const FNuxConfiguration& Configuration)
{
  auto* Action = NewObject<UNuxPresentExperienceAsyncAction>();
  Action->Context = WorldContextObject;
  Action->Source = Source;
  Action->Configuration = Configuration;
  return Action;
}

void UNuxPresentExperienceAsyncAction::Activate()
{
  if (bActivated) return;
  bActivated = true;
  auto* Client = ResolveNux(Context);
  TWeakObjectPtr<UNuxPresentExperienceAsyncAction> Weak(this);
  if (!Client)
  {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() {
      if (Weak.IsValid())
      {
        Weak->Failure.Broadcast(nullptr, FNuxOutcome(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required.")));
        Weak->SetReadyToDestroy();
      }
    });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Present(Source, Configuration, FNuxPresentCompletion::CreateLambda([Weak](const TNuxieResult<UNuxPresentationHandle*>& Result) {
    if (!Weak.IsValid()) return;
    if (!Result.IsSuccess())
    {
      Weak->Failure.Broadcast(nullptr, FNuxOutcome(), Result.GetError());
      Weak->SetReadyToDestroy();
      return;
    }
    UNuxPresentationHandle* Handle = Result.GetValue();
    Weak->ActiveHandle = Handle;
    if (Handle)
    {
      if (Handle->bHasOutcome)
      {
        Weak->Presented.Broadcast(Handle, Handle->Outcome, FNuxieError());
        Weak->Outcome.Broadcast(Handle, Handle->Outcome, FNuxieError());
        Weak->ActiveHandle = nullptr;
        Weak->SetReadyToDestroy();
        return;
      }
      Handle->OnOutcome.AddDynamic(Weak.Get(), &UNuxPresentExperienceAsyncAction::HandleOutcome);
    }
    Weak->Presented.Broadcast(Handle, FNuxOutcome(), FNuxieError());
    if (!Handle) Weak->SetReadyToDestroy();
  }));
}

void UNuxPresentExperienceAsyncAction::HandleOutcome(const FNuxOutcome& InOutcome)
{
  UNuxPresentationHandle* FinishedHandle = ActiveHandle.Get();
  ActiveHandle = nullptr;
  Outcome.Broadcast(FinishedHandle, InOutcome, FNuxieError());
  SetReadyToDestroy();
}
