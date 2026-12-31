// Fill out your copyright notice in the Description page of Project Settings.


#include "VSCameraComponent.h"
#include "CameraModeDataAsset.h"
#include "StateManagerComponent.h"
#include "VSCameraLeanModifier.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include  "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/CameraModifier_CameraShake.h"
#include "Shakes/DefaultCameraShakeBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogVSCamera, Log, All);

namespace
{
	// Se il modo precedente non aveva limite di lag (0), il nuovo limite parte da qui e si stringe piano.
	constexpr float UnlimitedLagStart = 500.f;
}

UVSCameraComponent::UVSCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	
}


void UVSCameraComponent::BeginPlay()
{
	Super::BeginPlay();

	CacheComponents();
	
	if (SpringArm) BlendedTargetOffset = SpringArm->TargetOffset;

	// La capsula scende nel tick del CMC: aggiorniamo dopo di lui, così la compensazione arriva nello stesso frame.
	if (const ACharacter* Char = Cast<ACharacter>(GetOwner()))
		AddTickPrerequisiteComponent(Char->GetCharacterMovement());
	
	if (AActor* Owner = GetOwner())
		if (UStateManagerComponent* SM = Owner->FindComponentByClass<UStateManagerComponent>())
			SM->OnStateChanged.AddUObject(this, &UVSCameraComponent::HandleStateChanged);
	
	if (DefaultMode)
		SetCameraMode(DefaultMode, false);
	else
		UE_LOG(LogTemp, Warning, TEXT("[VSCamera] DefaultMode non assegnata su %s"), *GetNameSafe(GetOwner()));
}

void UVSCameraComponent::TickComponent(float DeltaTime, enum ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	
	if (!TargetMode) return;
	
	const float Speed = TargetMode->BlendInterpSpeed;
	
	if (SpringArm)
	{
		SpringArm->TargetArmLength = FMath::FInterpTo(SpringArm->TargetArmLength, TargetMode->TargetArmLength,DeltaTime, Speed);
		SpringArm->SocketOffset = FMath::VInterpTo(SpringArm->SocketOffset, TargetMode->SocketOffset,DeltaTime, Speed);
		BlendedTargetOffset     = FMath::VInterpTo(BlendedTargetOffset, TargetMode->TargetSocket, DeltaTime, Speed);
		SpringArm->TargetOffset = BlendedTargetOffset + FVector(0.f, 0.f, HeightCompensation);
		
		// Lag e sonda si interpolano come il resto: copiati al volo facevano saltare la camera al cambio di stato.
		SpringArm->CameraLagSpeed         = FMath::FInterpTo(SpringArm->CameraLagSpeed, TargetMode->CameraLagSpeed, DeltaTime, Speed);
		SpringArm->CameraRotationLagSpeed = FMath::FInterpTo(SpringArm->CameraRotationLagSpeed, TargetMode->CameraRotationLagSpeed, DeltaTime, Speed);
		SpringArm->ProbeSize              = FMath::FInterpTo(SpringArm->ProbeSize, TargetMode->ProbeSize, DeltaTime, Speed);

		// Max Distance: 0 vuol dire nessun limite. Toglierlo non fa salti, stringerlo sì: quindi si stringe piano.
		const float TargetLagMax = TargetMode->CameraLagMaxDistance;
		if (TargetLagMax <= 0.f)
		{
			SpringArm->CameraLagMaxDistance = 0.f;
		}
		else
		{
			if (SpringArm->CameraLagMaxDistance <= 0.f) SpringArm->CameraLagMaxDistance = UnlimitedLagStart;
			SpringArm->CameraLagMaxDistance = FMath::FInterpTo(SpringArm->CameraLagMaxDistance, TargetLagMax, DeltaTime, Speed);
		}
	}
	if (Camera)
		Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView, TargetMode->FieldOfView,DeltaTime, Speed));
	
#pragma region LEAN
	
	RegisterLeanModifiers();
	
	const float Target = FMath::Clamp(LeanInput * TargetMode->LeanMultiplier, -TargetMode->MaxLeanAngle, TargetMode->MaxLeanAngle);
	CurrentLeanRoll = FMath::FInterpTo(CurrentLeanRoll, Target, DeltaTime, TargetMode->LeanInterpSpeed);
	
#pragma endregion
	
	UpdateContinuousEvent();
}


void UVSCameraComponent::CacheComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	
	SpringArm = Owner->FindComponentByClass<USpringArmComponent>();
	Camera = Owner->FindComponentByClass<UCameraComponent>();
	
	if (!SpringArm) UE_LOG(LogTemp, Warning, TEXT("[VSCamera] Nessuno SpringArm su %s"), *GetNameSafe(Owner));
	if (!Camera)    UE_LOG(LogTemp, Warning, TEXT("[VSCamera] Nessuna CameraComponent su %s"), *GetNameSafe(Owner));
	
}

void UVSCameraComponent::HandleStateChanged(const FString& StateKey)
{
	const TObjectPtr<UCameraModeDataAsset>* Found = StateModes.Find(StateKey);
	UCameraModeDataAsset* Mode = Found ? Found->Get() : nullptr;
	
	// Lo stato vecchio è finito: i suoi eventi non valgono più, anche se quello nuovo non ha un DA.
	EventMode = Mode;
	SetCameraMode(Mode);	// con null non fa niente: resta l'inquadratura di prima
}

void UVSCameraComponent::RegisterLeanModifiers()
{
	if (bModifiersRegistered) return;
	
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!OwnerPawn) return;

	APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController());
	if (!PC || !PC->PlayerCameraManager) return; // pawn non ancora posseduto -> riprova il prossimo tick
	
	LeanModifier = Cast<UVSCameraLeanModifier>(PC->PlayerCameraManager->AddNewCameraModifier(UVSCameraLeanModifier::StaticClass()));
	
	if (LeanModifier)
	{
		LeanModifier->OwnerComp = this;
		bModifiersRegistered = true;
	}
}


void UVSCameraComponent::SetCameraMode(UCameraModeDataAsset* Mode, bool Immediate)
{
	if (!Mode) return;
	TargetMode = Mode;
	EventMode = Mode;
	
	if (SpringArm)
	{
		SpringArm->bEnableCameraLag         = Mode->bEnableCameraLag;
		SpringArm->bEnableCameraRotationLag = Mode->bEnableCameraRotationLag;
		SpringArm->bDoCollisionTest         = Mode->bDoCollisionTest;
	}
	
	if (Immediate)
	{
		if (SpringArm)
		{
			SpringArm->TargetArmLength          = Mode->TargetArmLength;
			SpringArm->SocketOffset             = Mode->SocketOffset;
			BlendedTargetOffset     = Mode->TargetSocket;
			SpringArm->TargetOffset = BlendedTargetOffset + FVector(0.f, 0.f, HeightCompensation);
			SpringArm->CameraLagSpeed           = Mode->CameraLagSpeed;
			SpringArm->CameraRotationLagSpeed   = Mode->CameraRotationLagSpeed;
			SpringArm->CameraLagMaxDistance     = Mode->CameraLagMaxDistance;
			SpringArm->ProbeSize                = Mode->ProbeSize;
		}
		
		if (Camera)
			Camera->SetFieldOfView(Mode->FieldOfView);
	}
}


#pragma region EVENTS

void UVSCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Il camera manager sopravvive al pawn: senza questo, dopo un respawn il tremolio resterebbe acceso.
	StopContinuousEvent(true);
	Super::EndPlay(EndPlayReason);
}

APlayerCameraManager* UVSCameraComponent::GetCameraManager() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const APlayerController* PC = OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
	return PC && PC->IsLocalController() ? PC->PlayerCameraManager : nullptr;
}

bool UVSCameraComponent::PlayOneShotEvent(FGameplayTag EventTag, float Scale)
{
	const FVSCameraEvent* Event = EventMode ? EventMode->FindOneShot(EventTag) : nullptr;
	if (!Event && DefaultMode) Event = DefaultMode->FindOneShot(EventTag);
	
	if (!Event || !Event->Pattern)
	{
		UE_LOG(LogVSCamera, Verbose, TEXT("%s: assente o vuoto in %s e nel Default Mode"), *EventTag.ToString(), *GetNameSafe(EventMode));
		return false;
	}
	
	// Un one-shot deve finire da solo: con Duration a 0 il pattern è infinito e nessuno lo fermerebbe.
	FCameraShakeInfo Info;
	Event->Pattern->GetShakePatternInfo(Info);
	if (Info.Duration.IsInfinite())
	{
		UE_LOG(LogVSCamera, Warning, TEXT("%s: Duration 0 = infinita. In un one-shot deve essere maggiore di 0."), *EventTag.ToString());
		return false;
	}
	
	return StartEvent(*Event, Scale, false) != nullptr;
}

TArray<FGameplayTag> UVSCameraComponent::GetAvailableEvents() const
{
	TArray<FGameplayTag> Tags;
	if (EventMode)
		for (const auto& Pair : EventMode->OneShotEvents) Tags.AddUnique(Pair.Key);
	if (DefaultMode)
		for (const auto& Pair : DefaultMode->OneShotEvents) Tags.AddUnique(Pair.Key);
	return Tags;
}

UCameraShakeBase* UVSCameraComponent::StartEvent(const FVSCameraEvent& Event, float Scale, bool bEndless)
{
	APlayerCameraManager* PCM = GetCameraManager();
	const UCameraShakePattern* Pattern = Event.Pattern;
	if (!PCM || !Pattern) return nullptr;
	
	FAddCameraShakeParams Params(Event.Scale * Scale);
	if (bEndless) Params.DurationOverride = UE_BIG_NUMBER;
	
	// Il pattern si tiene dentro tempo e blend mentre suona: si lavora su una copia, quello del DA resta intatto.
	Params.Initializer.BindLambda([Pattern](UCameraShakeBase* Shake)
	{
		Shake->SetRootShakePattern(DuplicateObject<UCameraShakePattern>(Pattern, Shake));
	});
	
	return PCM->StartCameraShake(UDefaultCameraShakeBase::StaticClass(), Params);
}

void UVSCameraComponent::UpdateContinuousEvent()
{
	// Senza camera manager (pawn non posseduto) non deve suonare niente: si riprova al prossimo tick.
	UCameraShakePattern* Wanted = EventMode && GetCameraManager() ? EventMode->ContinuousEvent.Pattern : nullptr;
	if (Wanted == ContinuousSource) return;
	
	StopContinuousEvent(false);	// false = sfuma con il Blend Out Time del pattern
	
	if (Wanted)
	{
		ContinuousShake = StartEvent(EventMode->ContinuousEvent, 1.f, true);
		ContinuousSource = ContinuousShake ? Wanted : nullptr;
	}
}

void UVSCameraComponent::StopContinuousEvent(bool bImmediately)
{
	if (ContinuousShake)
		if (APlayerCameraManager* PCM = ContinuousShake->GetCameraManager())	// quello su cui era partito
			PCM->StopCameraShake(ContinuousShake, bImmediately);
	
	ContinuousShake = nullptr;
	ContinuousSource = nullptr;
}

#pragma endregion

