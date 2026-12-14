// Fill out your copyright notice in the Description page of Project Settings.


#include "States/PipeState.h"

#include "Components/CapsuleComponent.h"
#include "Data/PipeDataAsset.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "MotionWarpingComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayActors/PipeActor.h"

namespace
{
	// In Walking il CMC tiene la capsula tra 1,9 e 2,4 cm sopra il pavimento: si punta a metà, come nel traversal.
	constexpr float WalkingFloorGap = 2.15f;
	// Il pavimento d'arrivo si cerca sul tetto, a questa distanza dall'asse del tubo verso il muro...
	constexpr float TopFloorProbeDistance = 60.f;
	// ...e fino a questa distanza sopra e sotto la cima del tubo.
	constexpr float TopFloorSearch = 30.f;
	// Nello sweep laterale in cima la capsula sta così sopra il pavimento d'arrivo, per non toccarlo.
	constexpr float ExitSideFloorGap = 5.f;
}

void UPipeState::OnEnterState(AActor* OwnerRef)
{
	Super::OnEnterState(OwnerRef);
	MeshBaseScale = PlayerRef->GetMesh()->GetRelativeScale3D();
	BreathTime = 0.f;
	BreathValue = 0.f;
	
	Pipe = LocoComp->PendingPipe;
	PipeDataAsset = Cast<UPipeDataAsset>(StateData);
	
	if (!Pipe || !PipeDataAsset) return;
	
	LocoComp->LocomotionMode = ELocomotionMode::Pipe;
	bExitCrouched = LocoComp->bIsCrouched;
	LocoComp->bIsCrouched = false;
	LocoComp->ResetFSMTransientState();
	
	if (AController* PC = PlayerRef->GetController()) PC->SetIgnoreMoveInput(true);
	CharacterMovementComponent->StopMovementImmediately();
	CharacterMovementComponent->SetMovementMode(MOVE_Flying);
	// RICORDA DA RotationRate = 0;
	
	bFromTop = LocoComp->bPendingPipeFromTop;

	StepCount = 0;
	Step = RootMotionZ(PipeDataAsset->ClimbUpLeft);
	ExitFloorZ = FindTopFloorZ();
	ExitZ = ExitFloorZ - RootMotionZ(PipeDataAsset->ExitTop);	// se l'hai già sdoppiata, va bene L o R: salgono uguale

	MotionWarping = PlayerRef->FindComponentByClass<UMotionWarpingComponent>();
	SetWorldCollision(false);	// per tutto lo stato la capsula ignora il mondo; i canali dei colpi restano

	if (!bFromTop)
	{
		// Dal basso: il punto lo dà il socket del tubo, e ce lo porta il motion warping.
		EnterMontage = PipeDataAsset->EnterBottom;
		EnterGrip = Pipe->GetBottomHangTransform();
		EntryZ = EnterGrip.GetLocation().Z;
		bRightHand = true;

		SetupBottomWarp();		// prima di far partire il montaggio
		PlayMontage(EnterMontage);
		bEnterStarted = true;
	}
	else
	{
		// Dall'alto: come prima. Scivola sul punto di partenza e la clip parte a fine scivolata.
		EnterMontage = PipeDataAsset->EnterTop;
		EnterGrip = Pipe->GetGripTransform(PipeDataAsset->GripDistance, 0.f);
		EntryZ = ExitFloorZ - RootMotionZ(EnterMontage);	// la quota dove ti lascia la clip
		bRightHand = false;

		const float GripYaw = EnterGrip.Rotator().Yaw;
		FVector StartFeet(EnterGrip.GetLocation().X, EnterGrip.GetLocation().Y, EntryZ);
		float StartYaw = GripYaw;

		if (EnterMontage)
		{
			const float StandHalfHeight = PlayerRef->GetDefaultHalfHeight();
			const FTransform End(FRotator(0.f, GripYaw, 0.f),
				FVector(EnterGrip.GetLocation().X, EnterGrip.GetLocation().Y, EntryZ + StandHalfHeight));

			const FTransform MeshRel = PlayerRef->GetMesh()->GetRelativeTransform();
			const FTransform RootMotion = EnterMontage->ExtractRootMotionFromTrackRange(
				0.f, EnterMontage->GetPlayLength(), FAnimExtractContext());
			const FTransform ActorDelta = MeshRel.Inverse() * RootMotion * MeshRel;

			const FTransform Start = ActorDelta.Inverse() * End;
			StartFeet = Start.GetLocation() - FVector(0.f, 0.f, StandHalfHeight);
			StartYaw = Start.Rotator().Yaw;
		}

		const FVector PlayerLocation = PlayerRef->GetActorLocation();
		const float FeetZ = PlayerLocation.Z - PlayerRef->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		SnapDeltaLoc = FVector(StartFeet.X - PlayerLocation.X, StartFeet.Y - PlayerLocation.Y, StartFeet.Z - FeetZ);
		SnapDeltaYaw = FMath::FindDeltaAngleDegrees(PlayerRef->GetActorRotation().Yaw, StartYaw);
		PrevAlpha = 0.f;
		bEnterStarted = false;	// la clip la fa partire il tick, a fine scivolata
	}

	Phase = EPipePhase::Entering;
	PhaseTime = 0.f;
}

void UPipeState::OnExitState()
{
	if (CurrentMontage != nullptr)
	{
		PlayerRef->GetMesh()->GetAnimInstance()->Montage_Stop(0.2, CurrentMontage);
		CurrentMontage = nullptr;
	}
	
	if (AController* PC = PlayerRef->GetController()) PC->SetIgnoreMoveInput(false);
	
	SetWorldCollision(true);
	if (CharacterMovementComponent->MovementMode == MOVE_Flying)	// se siamo in FALLING rimanici
		CharacterMovementComponent->SetMovementMode(MOVE_Walking);
	Pipe = nullptr;
	
	PlayerRef->GetMesh()->SetRelativeScale3D(MeshBaseScale);
	Super::OnExitState();
}

void UPipeState::TickState(float DeltaTime)
{
	Super::TickState(DeltaTime);
	
	if (!Pipe || !PipeDataAsset)
	{
		StateManager->SwitchStateByKey("Idle");
		return;
	}
	UpdateAnimationParameters(DeltaTime);
	
	PhaseTime += DeltaTime;

	switch (Phase)
	{
		case EPipePhase::Entering:
		{
			if (bFromTop && !bEnterStarted)
			{
				// Dall'alto: scivolo sul punto di partenza, poi parte la clip.
				const float A = FMath::SmoothStep(0.f, 1.f, PhaseTime / FMath::Max(PipeDataAsset->EnterTopSnapTime, 0.01f));
				const float D = A - PrevAlpha;
				PrevAlpha = A;
				PlayerRef->AddActorWorldOffset(SnapDeltaLoc * D);
				PlayerRef->AddActorWorldRotation(FRotator(0.f, SnapDeltaYaw * D, 0.f));

				if (A >= 1.f)
				{
					PlayMontage(EnterMontage);
					bEnterStarted = true;
				}
			}

			// Fine clip: aggancio esatto sul punto di presa e resto appeso.
			if (bEnterStarted && IsAtEnd(EnterMontage))
			{
				PlayerRef->SetActorLocationAndRotation(EnterGrip.GetLocation(), FRotator(0.f, EnterGrip.Rotator().Yaw, 0.f));
				SetRootZ(EntryZ);
				CharacterMovementComponent->StopMovementImmediately();
				Phase = EPipePhase::Hanging;
			}
			break;
		}
		
		case EPipePhase::Hanging:
		{
			CharacterMovementComponent->Velocity = FVector::ZeroVector;
			SetRootZ(EntryZ + StepCount * Step);

			const float Y = LocoComp->MoveInput.Y;

				if (Y > PipeDataAsset->InputThreshold)
			{
				if (RootZ() >= ExitZ - 1.f) StartTopExit();		// già alla quota d'uscita
				else StartStroke(true);
			}
			else if (Y < -PipeDataAsset->InputThreshold && RootZ() - Step >= Pipe->GetBaseZ() - 1.f)
			{
				StartStroke(false);
			}
			break;
		}

		case EPipePhase::Climbing:
		{
			// In cima: taglio la bracciata alla quota d'uscita e parte ExitTop.
			if (bGoingUp && RootZ() >= ExitZ)
			{
				SetRootZ(ExitZ);
				StartTopExit();
				break;
			}

			if (IsAtEnd(CurrentMontage))
			{
				CharacterMovementComponent->StopMovementImmediately();
				StepCount += bGoingUp ? 1 : -1;
				SetRootZ(EntryZ + StepCount * Step);
				bRightHand = !bRightHand;
				Phase = EPipePhase::Hanging;
			}
			break;
		}

		case EPipePhase::Exiting:
		{
			UpdateExitGroundSnap(DeltaTime);
			break;	// la fine la decide OnExitMontageBlendingOut
		}
		
	}
	UpdateBreath(DeltaTime);
}

void UPipeState::OnCrouch()
{
	if (Phase == EPipePhase::Entering || Phase == EPipePhase::Exiting) return;
	
	LocoComp->bBlockPipeAttach = true;
	
	if (RootZ() <= Pipe->GetBaseZ() + 1)	// base level
	{
		ExitToGround();
		return;
	}
	if (PipeDataAsset->DetachPush > 0)
		CharacterMovementComponent->Velocity = -Pipe->GetClimbFacing() * PipeDataAsset->DetachPush;
	
	SetWorldCollision(true);	// staccandoti cadi: la capsula deve tornare a sentire il pavimento
	CharacterMovementComponent->SetMovementMode(MOVE_Falling);
}


// ---- HELPERS ----

void UPipeState::PlayMontage(UAnimMontage* AnimMontage)
{
	if (AnimMontage == nullptr) return;
	
	PlayerRef->GetMesh()->GetAnimInstance()->Montage_Play(AnimMontage);
	CurrentMontage = AnimMontage;
}

bool UPipeState::IsAtEnd(UAnimMontage* AnimMontage)
{
	if (AnimMontage == nullptr) return true;
	const UAnimInstance* AnimInstance = PlayerRef->GetMesh()->GetAnimInstance();
	if (!AnimInstance) return true;
	
	if (!AnimInstance->Montage_IsActive(AnimMontage)) return true;
	
	return AnimInstance->Montage_GetPosition(AnimMontage) >= AnimMontage->GetPlayLength() - 0.01f;
}

void UPipeState::SetRootZ(float Z)
{
	const FVector PlayerLoc = PlayerRef->GetTransform().GetLocation();
	PlayerRef->SetActorLocation(FVector(PlayerLoc.X, PlayerLoc.Y, Z + PlayerRef->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
}

float UPipeState::RootZ() const
{
	return PlayerRef->GetActorLocation().Z - PlayerRef->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

void UPipeState::ExitToGround()
{
	StateManager->SwitchStateByKey(bExitCrouched ? "Crouch_Idle" : "Idle");
}

float UPipeState::RootMotionZ(UAnimMontage* AnimMontage) const
{
	if (AnimMontage == nullptr) return 0.0f;	
	return FMath::Abs(AnimMontage->ExtractRootMotionFromTrackRange(0, AnimMontage->GetPlayLength(), FAnimExtractContext()).GetTranslation().Z);
}

void UPipeState::StartStroke(bool bUp)
{
	UAnimMontage* M = bUp ? (bRightHand ? PipeDataAsset->ClimbUpLeft : PipeDataAsset->ClimbUpRight)
						: (bRightHand ? PipeDataAsset->ClimbDownRight : PipeDataAsset->ClimbDownLeft);
	
	PlayMontage(M);
	bGoingUp = bUp;
	Phase = EPipePhase::Climbing;
}

void UPipeState::UpdateBreath(float DeltaTime)
{
	float Target = 0.f;
	if (Phase == EPipePhase::Hanging)
	{
		BreathTime += DeltaTime;
		const float Period = FMath::Max(PipeDataAsset->BreathPeriod, 0.1f);
		Target = 0.5f * (1.f - FMath::Cos(2.f * PI * BreathTime / Period));	// 0..1, parte da 0
	}
	else
	{
		BreathTime = 0.f;	// fuori da Hanging il respiro rientra
	}

	BreathValue = FMath::FInterpTo(BreathValue, Target, DeltaTime, 8.f);

	FVector Scale = MeshBaseScale;
	Scale.Z *= 1.f + PipeDataAsset->BreathAmount * BreathValue;
	PlayerRef->GetMesh()->SetRelativeScale3D(Scale);
}

void UPipeState::SetWorldCollision(bool bOn)
{
	UCapsuleComponent* Capsule = PlayerRef->GetCapsuleComponent();
	const ECollisionResponse Response = bOn ? ECR_Block : ECR_Ignore;
	Capsule->SetCollisionResponseToChannel(ECC_WorldStatic, Response);
	Capsule->SetCollisionResponseToChannel(ECC_WorldDynamic, Response);
}

void UPipeState::StartTopExit()
{
	CharacterMovementComponent->StopMovementImmediately();

	UAnimMontage* ExitMontage = PickTopExit();
	UAnimInstance* AnimInstance = PlayerRef->GetMesh()->GetAnimInstance();
	if (!ExitMontage || !AnimInstance)
	{
		Phase = EPipePhase::Hanging;	// niente clip d'uscita: resto appeso
		return;
	}
	
	PlayMontage(ExitMontage);

	FOnMontageBlendingOutStarted BlendingOut;
	BlendingOut.BindUObject(this, &UPipeState::OnExitMontageBlendingOut);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOut, ExitMontage);

	Phase = EPipePhase::Exiting;
}

UAnimMontage* UPipeState::PickTopExit() const
{
	UAnimMontage* RightExit = PipeDataAsset->ExitTop;
	UAnimMontage* LeftExit = PipeDataAsset->ExitTopLeft;
	if (!LeftExit) return RightExit;
	
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Pipe->GetClimbFacing().GetSafeNormal2D());
	
	const bool bRightFree = IsExitSideFree(Right);
	const bool bLeftFree = IsExitSideFree(-Right);
	
	if (bRightFree && bLeftFree) return bRightHand ? RightExit : LeftExit;
	return (!bRightFree && bLeftFree) ? LeftExit : RightExit;
}

// Sweep della capsula: parte da dove l'uscita posa il personaggio sul tetto (lo stesso punto
// di FindTopFloorZ) e va di lato di ExitSideClearance.
// Lato libero = nessun ostacolo per ExitSideClearance E pavimento in fondo: il vuoto conta come occupato.
bool UPipeState::IsExitSideFree(const FVector& Side) const
{
	const UCapsuleComponent* Capsule = PlayerRef->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	UWorld* World = PlayerRef->GetWorld();

	const FVector Landing = Pipe->GetActorLocation() + Pipe->GetClimbFacing() * TopFloorProbeDistance;
	const FVector Start(Landing.X, Landing.Y, ExitFloorZ + ExitSideFloorGap + HalfHeight);
	const FVector End = Start + Side * PipeDataAsset->ExitSideClearance;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PipeExitSide), false, PlayerRef);
	Params.AddIgnoredActor(Pipe);
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();

	// 1. Ostacoli: la capsula scorre di lato.
	FHitResult Hit;
	const bool bBlocked = World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Channel,
		FCollisionShape::MakeCapsule(Radius, HalfHeight), Params);

	// 2. Vuoto: dai piedi della capsula, in fondo, ci dev'essere pavimento entro TopFloorSearch sotto il tetto.
	const FVector FeetEnd = End - FVector(0.f, 0.f, HalfHeight);
	const FVector FloorEnd(FeetEnd.X, FeetEnd.Y, ExitFloorZ - TopFloorSearch);
	FHitResult FloorHit;
	const bool bHasFloor = !bBlocked && World->LineTraceSingleByChannel(FloorHit, FeetEnd, FloorEnd, Channel, Params);

	if (PipeDataAsset->bDrawExitSideDebug)
	{
		const FColor SweepColor = bBlocked ? FColor::Red : FColor::Green;
		DrawDebugLine(World, Start, End, SweepColor, false, 3.f);
		DrawDebugCapsule(World, bBlocked ? Hit.Location : End, HalfHeight, Radius, FQuat::Identity, SweepColor, false, 3.f);
		if (!bBlocked)
		{
			DrawDebugLine(World, FeetEnd, bHasFloor ? FloorHit.ImpactPoint : FloorEnd,
				bHasFloor ? FColor::Green : FColor::Red, false, 3.f, 0, 2.f);
		}
	}
	return !bBlocked && bHasFloor;
}



void UPipeState::OnExitMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted)
{
	// Interrotto vuol dire che l'ha fermato OnExitState: non c'è niente da fare.
	if (bInterrupted || Phase != EPipePhase::Exiting || !Pipe) return;

	CurrentMontage = nullptr;				// sta già sfumando da solo
	SetRootZ(ExitFloorZ + WalkingFloorGap);	// dopo lo snap qui non si muove quasi niente
	ExitToGround();
}

// Quota vera del pavimento sopra il bordo. Se la traccia non lo trova, resta la cima del tubo.
float UPipeState::FindTopFloorZ() const
{
	const float TopZ = Pipe->GetTopZ();
	const FVector Probe = Pipe->GetActorLocation() + Pipe->GetClimbFacing() * TopFloorProbeDistance;
	const FVector Start(Probe.X, Probe.Y, TopZ + TopFloorSearch);
	const FVector End(Probe.X, Probe.Y, TopZ - TopFloorSearch);

	// Canale della capsula, ma con le risposte di default: durante l'uscita le sue risposte al mondo sono spente.
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(PipeTopFloor), false, PlayerRef);
	FHitResult Hit;
	const bool bHit = PlayerRef->GetWorld()->LineTraceSingleByChannel(
		Hit, Start, End, PlayerRef->GetCapsuleComponent()->GetCollisionObjectType(), Params);

	return (bHit && !Hit.bStartPenetrating) ? Hit.ImpactPoint.Z : TopZ;
}

// A salita finita porta piano la capsula all'altezza che il CMC vorrà in Walking:
// così al cambio di modalità non resta niente da correggere.
void UPipeState::UpdateExitGroundSnap(float DeltaTime)
{
	if (FMath::Abs(CharacterMovementComponent->Velocity.Z) > PipeDataAsset->GroundSnapMaxVerticalSpeed) return;

	const float Error = ExitFloorZ + WalkingFloorGap - RootZ();
	if (FMath::Abs(Error) > PipeDataAsset->GroundSnapMaxDistance) return;

	SetRootZ(RootZ() + Error * FMath::Clamp(DeltaTime * PipeDataAsset->GroundSnapSpeed, 0.f, 1.f));
}

// Il warp porta il root, nel frame in cui le mani prendono il tubo (fine finestra), dove deve stare
// perché il resto della clip, che non viene toccato, finisca esatto sul socket.
void UPipeState::SetupBottomWarp()
{
	if (!MotionWarping || !EnterMontage) return;

	TArray<FMotionWarpingWindowData> Windows;
	UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(
		EnterMontage, PipeDataAsset->EnterWarpName, Windows);
	if (Windows.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Pipe: nel montaggio d'ingresso manca la finestra %s"), *PipeDataAsset->EnterWarpName.ToString());
		return;
	}

	// Root motion da fine finestra a fine clip, nello spazio dell'attore.
	const FTransform MeshRel = PlayerRef->GetMesh()->GetRelativeTransform();
	const FTransform Rest = EnterMontage->ExtractRootMotionFromTrackRange(
		Windows[0].EndTime, EnterMontage->GetPlayLength(), FAnimExtractContext());
	const FTransform RestDelta = MeshRel.Inverse() * Rest * MeshRel;

	// Il socket è ai piedi: lo porto al centro capsula, lo arretro del resto della clip e lo riporto ai piedi.
	const float HalfHeight = PlayerRef->GetDefaultHalfHeight();
	const FTransform End(FRotator(0.f, EnterGrip.Rotator().Yaw, 0.f), EnterGrip.GetLocation() + FVector(0.f, 0.f, HalfHeight));
	const FTransform Target = RestDelta.Inverse() * End;

	MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(PipeDataAsset->EnterWarpName,
		Target.GetLocation() - FVector(0.f, 0.f, HalfHeight), FRotator(0.f, Target.Rotator().Yaw, 0.f));
}
