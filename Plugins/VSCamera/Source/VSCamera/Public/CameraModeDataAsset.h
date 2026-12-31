// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CameraModeDataAsset.generated.h"

class UCameraShakePattern;

/** Un evento di camera: che tremolio fare e quanto forte. Pattern vuoto = non succede niente. */
USTRUCT(BlueprintType)
struct FVSCameraEvent
{
	GENERATED_BODY()

	/** Instanced: lo shake vive dentro il DA. Scegli il tipo (di solito Perlin Noise) e compila i campi. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category = "Event")
	TObjectPtr<UCameraShakePattern> Pattern;

	/** Intensità generale: moltiplica tutte le ampiezze del pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Event", meta=(ClampMin="0.0"))
	float Scale = 1.f;
};


/**
 * 
 */
UCLASS(BlueprintType)
class VSCAMERA_API UCameraModeDataAsset : public UDataAsset
{
	GENERATED_BODY()
	
	public:
	// --- Arm
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Arm")
	float TargetArmLength = 280.f;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Arm")
	FVector SocketOffset = FVector(0, 65.f, 35.f);
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Arm")
	FVector TargetSocket = FVector(0, 15.f, 10.f);
	
	// --- Lens
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lens")
	float FieldOfView = 76.f;
	
	
	// --- Lag
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lag")
	bool bEnableCameraLag = true;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lag")
	bool bEnableCameraRotationLag = true;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lag", meta=(EditCondition="bEnableCameraLag"))
	float CameraLagSpeed = 10.f;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lag", meta=(EditCondition="bEnableCameraRotationLag"))
	float CameraRotationLagSpeed = 12.f;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Lag", meta=(EditCondition="bEnableCameraLag"))
	float CameraLagMaxDistance = 0.f;
	
	
	// --- Collision (future)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Collision")
	bool bDoCollisionTest = true;	
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Camera|Collision")
	float ProbeSize = 12.f;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Blend", meta=(ClampMin="0.0"))
	float BlendInterpSpeed = 10.f;
	
	
	// --- Events
	/** Evento continuo: parte quando entri nello stato e sfuma quando esci. Qui la Duration del pattern non conta. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Events")
	FVSCameraEvent ContinuousEvent;

	/** Eventi one-shot, da lanciare con PlayOneShotEvent. Quelli del Default Mode valgono in tutti gli stati. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Events", meta=(Categories="Camera.Event"))
	TMap<FGameplayTag, FVSCameraEvent> OneShotEvents;

	/** Null se questo DA non ha l'evento. */
	const FVSCameraEvent* FindOneShot(const FGameplayTag& EventTag) const;
	
	
	// --- Lean 
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Lean")
	float LeanMultiplier = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Lean", meta=(ClampMin="0.0"))
	float MaxLeanAngle = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera|Lean", meta=(ClampMin="0.0"))
	float LeanInterpSpeed = 7.f;
};
