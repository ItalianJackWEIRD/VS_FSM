// Fill out your copyright notice in the Description page of Project Settings.


#include "CameraModeDataAsset.h"

const FVSCameraEvent* UCameraModeDataAsset::FindOneShot(const FGameplayTag& EventTag) const
{
	// Scorro la mappa invece di usare Find, per il bug dell'editor UE-177409.
	for (const TPair<FGameplayTag, FVSCameraEvent>& Pair : OneShotEvents)
		if (Pair.Key == EventTag) return &Pair.Value;

	return nullptr;
}
