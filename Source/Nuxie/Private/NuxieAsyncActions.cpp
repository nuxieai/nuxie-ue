#include "NuxieAsyncActions.h"
#include "NuxieSession.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
namespace {
UNuxieSubsystem* Resolve(UObject* Context) {
  if (auto Instance = Cast<UGameInstance>(Context)) return Instance->GetSubsystem<UNuxieSubsystem>();
  if (auto Subsystem = Cast<UNuxieSubsystem>(Context)) return Subsystem;
  UWorld* World = GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull);
  return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UNuxieSubsystem>() : nullptr;
}
}

UNuxieConfigureAsyncAction* UNuxieConfigureAsyncAction::Configure(UObject* WorldContextObject, const FNuxieOptions& Options) {
  auto* Action = NewObject<UNuxieConfigureAsyncAction>();
  Action->Context = WorldContextObject;
  Action->Options = Options;
  return Action;
}
void UNuxieConfigureAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieConfigureAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Configure(Options, FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieShutdownAsyncAction* UNuxieShutdownAsyncAction::Shutdown(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieShutdownAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieShutdownAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieShutdownAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Shutdown(FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieIdentifyAsyncAction* UNuxieIdentifyAsyncAction::Identify(UObject* WorldContextObject, const FString& CustomerId, const FNuxieIdentityOptions& Options) {
  auto* Action = NewObject<UNuxieIdentifyAsyncAction>();
  Action->Context = WorldContextObject;
  Action->CustomerId = CustomerId;
  Action->Options = Options;
  return Action;
}
void UNuxieIdentifyAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieIdentifyAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Identify(CustomerId, Options, FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieResetAsyncAction* UNuxieResetAsyncAction::Reset(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieResetAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieResetAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieResetAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Reset(FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieGetIdentityAsyncAction* UNuxieGetIdentityAsyncAction::GetIdentity(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieGetIdentityAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieGetIdentityAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieGetIdentityAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->GetIdentity(FNuxieIdentityCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieIdentity>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieCheckFeatureAsyncAction* UNuxieCheckFeatureAsyncAction::CheckFeature(UObject* WorldContextObject, const FString& FeatureId, const FNuxieFeatureQuery& Query) {
  auto* Action = NewObject<UNuxieCheckFeatureAsyncAction>();
  Action->Context = WorldContextObject;
  Action->FeatureId = FeatureId;
  Action->Query = Query;
  return Action;
}
void UNuxieCheckFeatureAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieCheckFeatureAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->CheckFeature(FeatureId, Query, FNuxieFeatureCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieFeatureAccess>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieSpendFeatureAsyncAction* UNuxieSpendFeatureAsyncAction::SpendFeature(UObject* WorldContextObject, const FString& FeatureId, const FNuxieSpendCommand& Command) {
  auto* Action = NewObject<UNuxieSpendFeatureAsyncAction>();
  Action->Context = WorldContextObject;
  Action->FeatureId = FeatureId;
  Action->Command = Command;
  return Action;
}
void UNuxieSpendFeatureAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieSpendFeatureAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->SpendFeature(FeatureId, Command, FNuxieSpendCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieSpendResult>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieRefreshFeaturesAsyncAction* UNuxieRefreshFeaturesAsyncAction::RefreshFeatures(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieRefreshFeaturesAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieRefreshFeaturesAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieRefreshFeaturesAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->RefreshFeatures(FNuxieRefreshFeaturesCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieFeatureCollection>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieTriggerAsyncAction* UNuxieTriggerAsyncAction::Trigger(UObject* WorldContextObject, const FString& EventName, const FNuxieProperties& Properties) {
  auto* Action = NewObject<UNuxieTriggerAsyncAction>();
  Action->Context = WorldContextObject;
  Action->EventName = EventName;
  Action->Properties = Properties;
  return Action;
}
void UNuxieTriggerAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieTriggerAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Trigger(EventName, Properties, FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieDismissAsyncAction* UNuxieDismissAsyncAction::Dismiss(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieDismissAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieDismissAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieDismissAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Dismiss(FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast();
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieNavigateAsyncAction* UNuxieNavigateAsyncAction::Navigate(UObject* WorldContextObject, const FString& Url) {
  auto* Action = NewObject<UNuxieNavigateAsyncAction>();
  Action->Context = WorldContextObject;
  Action->Url = Url;
  return Action;
}
void UNuxieNavigateAsyncAction::Activate() {
  if (bActivated) return;
  bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieNavigateAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->Navigate(Url, FNuxieNavigateCompletion::CreateLambda([Weak](const TNuxieResult<bool>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieCanHandleWebClaimUrlAsyncAction* UNuxieCanHandleWebClaimUrlAsyncAction::CanHandleWebClaimUrl(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter) {
  auto* Action = NewObject<UNuxieCanHandleWebClaimUrlAsyncAction>();
  Action->Context = WorldContextObject; Action->Url = Url; Action->ClaimQueryParameter = ClaimQueryParameter;
  return Action;
}
void UNuxieCanHandleWebClaimUrlAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieCanHandleWebClaimUrlAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(false, NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->CanHandleWebClaimUrl(Url, ClaimQueryParameter, FNuxieWebClaimCheckCompletion::CreateLambda([Weak](const TNuxieResult<bool>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(false, Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieHandleDeepLinkAsyncAction* UNuxieHandleDeepLinkAsyncAction::HandleDeepLink(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter) {
  auto* Action = NewObject<UNuxieHandleDeepLinkAsyncAction>();
  Action->Context = WorldContextObject; Action->Url = Url; Action->ClaimQueryParameter = ClaimQueryParameter;
  return Action;
}
void UNuxieHandleDeepLinkAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieHandleDeepLinkAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieOptionalWebClaimRedemption(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->HandleDeepLink(Url, ClaimQueryParameter, FNuxieOptionalWebClaimCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieOptionalWebClaimRedemption>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieOptionalWebClaimRedemption(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieHandleIntentAsyncAction* UNuxieHandleIntentAsyncAction::HandleIntent(UObject* WorldContextObject, const FString& ClaimQueryParameter) {
  auto* Action = NewObject<UNuxieHandleIntentAsyncAction>();
  Action->Context = WorldContextObject; Action->ClaimQueryParameter = ClaimQueryParameter;
  return Action;
}
void UNuxieHandleIntentAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieHandleIntentAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieOptionalWebClaimRedemption(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->HandleIntent(ClaimQueryParameter, FNuxieOptionalWebClaimCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieOptionalWebClaimRedemption>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieOptionalWebClaimRedemption(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieRedeemWebClaimUrlAsyncAction* UNuxieRedeemWebClaimUrlAsyncAction::RedeemWebClaimUrl(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter) {
  auto* Action = NewObject<UNuxieRedeemWebClaimUrlAsyncAction>();
  Action->Context = WorldContextObject; Action->Url = Url; Action->ClaimQueryParameter = ClaimQueryParameter;
  return Action;
}
void UNuxieRedeemWebClaimUrlAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieRedeemWebClaimUrlAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieWebClaimRedemptionResult(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->RedeemWebClaimUrl(Url, ClaimQueryParameter, FNuxieWebClaimCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieWebClaimRedemptionResult>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieWebClaimRedemptionResult(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieRedeemWebClaimTokenAsyncAction* UNuxieRedeemWebClaimTokenAsyncAction::RedeemWebClaimToken(UObject* WorldContextObject, const FString& Token) {
  auto* Action = NewObject<UNuxieRedeemWebClaimTokenAsyncAction>();
  Action->Context = WorldContextObject; Action->Token = Token;
  return Action;
}
void UNuxieRedeemWebClaimTokenAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieRedeemWebClaimTokenAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieWebClaimRedemptionResult(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->RedeemWebClaimToken(Token, FNuxieWebClaimCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieWebClaimRedemptionResult>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieWebClaimRedemptionResult(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxiePrepareWebSessionAsyncAction* UNuxiePrepareWebSessionAsyncAction::PrepareWebSession(UObject* WorldContextObject, const FNuxieWebSessionRequest& Request) {
  auto* Action = NewObject<UNuxiePrepareWebSessionAsyncAction>();
  Action->Context = WorldContextObject; Action->Request = Request;
  return Action;
}
void UNuxiePrepareWebSessionAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxiePrepareWebSessionAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieWebSession(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->PrepareWebSession(Request, FNuxieWebSessionCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieWebSession>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieWebSession(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieOpenWebSessionAsyncAction* UNuxieOpenWebSessionAsyncAction::OpenWebSession(UObject* WorldContextObject, const FNuxieWebSessionRequest& Request) {
  auto* Action = NewObject<UNuxieOpenWebSessionAsyncAction>();
  Action->Context = WorldContextObject; Action->Request = Request;
  return Action;
}
void UNuxieOpenWebSessionAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieOpenWebSessionAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieWebSession(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->OpenWebSession(Request, FNuxieWebSessionCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieWebSession>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieWebSession(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieOpenPreparedWebSessionAsyncAction* UNuxieOpenPreparedWebSessionAsyncAction::OpenPreparedWebSession(UObject* WorldContextObject, const FNuxieWebSession& WebSession) {
  auto* Action = NewObject<UNuxieOpenPreparedWebSessionAsyncAction>();
  Action->Context = WorldContextObject; Action->WebSession = WebSession;
  return Action;
}
void UNuxieOpenPreparedWebSessionAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieOpenPreparedWebSessionAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->OpenWebSession(WebSession, FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(FNuxieError());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieGetWebSessionStatusAsyncAction* UNuxieGetWebSessionStatusAsyncAction::GetWebSessionStatus(UObject* WorldContextObject, const FString& SessionId) {
  auto* Action = NewObject<UNuxieGetWebSessionStatusAsyncAction>();
  Action->Context = WorldContextObject; Action->SessionId = SessionId;
  return Action;
}
void UNuxieGetWebSessionStatusAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieGetWebSessionStatusAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(FNuxieWebSessionStatus(), NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->GetWebSessionStatus(SessionId, FNuxieWebSessionStatusCompletion::CreateLambda([Weak](const TNuxieResult<FNuxieWebSessionStatus>& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(Result.GetValue(), FNuxieError());
    else Weak->Failure.Broadcast(FNuxieWebSessionStatus(), Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}

UNuxieReconcilePendingWebSessionAsyncAction* UNuxieReconcilePendingWebSessionAsyncAction::ReconcilePendingWebSession(UObject* WorldContextObject) {
  auto* Action = NewObject<UNuxieReconcilePendingWebSessionAsyncAction>();
  Action->Context = WorldContextObject;
  return Action;
}
void UNuxieReconcilePendingWebSessionAsyncAction::Activate() {
  if (bActivated) return; bActivated = true;
  auto* Client = Resolve(Context);
  TWeakObjectPtr<UNuxieReconcilePendingWebSessionAsyncAction> Weak(this);
  if (!Client) {
    FNuxieSession::Defer([KeepAlive = TStrongObjectPtr<UBlueprintAsyncActionBase>(this), Weak]() { if (Weak.IsValid()) { Weak->Failure.Broadcast(NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("A valid game instance is required."))); Weak->SetReadyToDestroy(); } });
    return;
  }
  RegisterWithGameInstance(Client->GetGameInstance());
  Client->ReconcilePendingWebSession(FNuxieCompletion::CreateLambda([Weak](const FNuxieResult& Result) {
    if (!Weak.IsValid()) return;
    if (Result.IsSuccess()) Weak->Success.Broadcast(FNuxieError());
    else Weak->Failure.Broadcast(Result.GetError());
    Weak->SetReadyToDestroy();
  }));
}
