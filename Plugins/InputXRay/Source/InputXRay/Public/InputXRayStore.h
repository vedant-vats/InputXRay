// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "InputXRayTypes.h"

/**
 * Process-wide log of what Input X-Ray has seen. Game thread only.
 * Readers poll GetSerial() and refresh when it changes.
 */
class INPUTXRAY_API FInputXRayStore
{
public:
	static FInputXRayStore& Get();

	void AddRawEvent(FInputXRayRawKeyEvent&& Event);
	TSharedRef<FInputXRayPress> AddPress(const FKey& Key, const FString& ClientLabel, uint32 UserIndex, double Time);

	const TArray<FInputXRayRawKeyEvent>& GetRawEvents() const { return RawEvents; }
	/** Oldest first. */
	const TArray<TSharedRef<FInputXRayPress>>& GetPresses() const { return Presses; }

	/** Call after changing a press in place. */
	void MarkChanged() { ++Serial; }
	uint32 GetSerial() const { return Serial; }

	void Clear();

	static constexpr int32 MaxRawEvents = 400;
	static constexpr int32 MaxPresses = 50;

private:
	TArray<FInputXRayRawKeyEvent> RawEvents;
	TArray<TSharedRef<FInputXRayPress>> Presses;
	int32 NextPressId = 1;
	uint32 Serial = 0;
};
