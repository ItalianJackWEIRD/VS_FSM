// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "VSCameraComponent.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UCameraModeDataAsset;
class UCameraShakeBase;
class UCameraShakePattern;
class APlayerCameraManager;
struct FVSCameraEvent;

UCLASS( ClassGroup=(Camera), meta=(BlueprintSpawnableComponent) )
class VSCAMERA_API UVSCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UVSCameraComponent();
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraModeDataAsset> DefaultMode;
	
	/** Chiave dello stato -> mood di camera. Le chiavi sono quelle della FSM. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera")
	TMap<FString, TObjectPtr<UCameraModeDataAsset>> StateModes;
	
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetCameraMode(UCameraModeDataAsset* Mode, bool bImmediate = false);
	
	// EVENTS
	/**
	 * Lancia un evento one-shot: lo cerca nel DA dello stato attivo, poi nel Default Mode.
	 * Se non c'è, o se il suo Pattern è vuoto, non fa niente e ritorna false.
	 */
	UFUNCTION(BlueprintCallable, Category = "Camera|Events", meta=(GameplayTagFilter="Camera.Event"))
	bool PlayOneShotEvent(FGameplayTag EventTag, float Scale = 1.f);
	
	/** Gli eventi che puoi lanciare adesso: quelli dello stato attivo più quelli del Default Mode. */
	UFUNCTION(BlueprintPure, Category = "Camera|Events")
	TArray<FGameplayTag> GetAvailableEvents() const;
	
	
	// LEAN
	void SetLeanAngle(float Angle) { LeanInput = Angle; }
	float GetCurrentLeanRoll() const { return CurrentLeanRoll; }
	
	// CROUCH
	void SetHeightCompensation(float Z) { HeightCompensation = Z; }
 
protected:
	virtual void BeginPlay() override;
	
	virtual void TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void CacheComponents();
	
	void HandleStateChanged(const FString& StateKey);
	
#pragma region EVENTS
	
	/** Camera manager del giocatore locale, null finché il pawn non è posseduto. */
	APlayerCameraManager* GetCameraManager() const;
	
	/** Fa partire lo shake di un evento. bEndless ignora la Duration del pattern. */
	UCameraShakeBase* StartEvent(const FVSCameraEvent& Event, float Scale, bool bEndless);
	
	/** Ogni tick: l'evento continuo in corso è quello del DA dello stato? Se no lo avvia, lo cambia o lo sfuma. */
	void UpdateContinuousEvent();
	void StopContinuousEvent(bool bImmediately);
	
	/** DA da cui si prendono gli eventi. Null se lo stato attivo non ne ha uno. */
	UPROPERTY(Transient)
	TObjectPtr<UCameraModeDataAsset> EventMode;
	
	/** Lo shake continuo in corso, e il pattern del DA da cui è nato. */
	UPROPERTY(Transient)
	TObjectPtr<UCameraShakeBase> ContinuousShake;
	
	UPROPERTY(Transient)
	TObjectPtr<UCameraShakePattern> ContinuousSource;
	
#pragma endregion
	
#pragma region CROUCH	
	
	float HeightCompensation = 0.f;
	
	/** Target Offset del blend, senza compensazione: il blend lavora su questo, non sul valore dello spring arm. */
	FVector BlendedTargetOffset = FVector::ZeroVector;
	
#pragma endregion	
	
#pragma region LEAN
	
	float LeanInput = 0.0f;
	float CurrentLeanRoll = 0.0f;
	bool bModifiersRegistered = false;
	
	void RegisterLeanModifiers();
	
	UPROPERTY(Transient)
	TObjectPtr<class UVSCameraLeanModifier> LeanModifier;

#pragma endregion
	
	UPROPERTY(Transient)
	TObjectPtr<USpringArmComponent> SpringArm;
	
	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;
	
	UPROPERTY(Transient)
	TObjectPtr<UCameraModeDataAsset> TargetMode;

		
};
