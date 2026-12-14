// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"

struct FInputXRayPressWork;
class SWidget;

/** What the analysis needs to know about the client a press belongs to. */
struct FInputXRayClientContext
{
	FString ClientLabel;
	/** The client's SViewport, identity only. */
	const SWidget* ViewportWidget = nullptr;
};

namespace InputXRay
{
	/** Rebuild the press's steps and headline from the evidence collected so far. */
	void AnalyzePress(FInputXRayPressWork& Work, const FInputXRayClientContext& Client);
}
