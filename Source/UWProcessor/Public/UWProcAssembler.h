// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWProcTypes.h"

/**
 * Turns processor source text into an FUWProcProgram.
 *
 * One instruction per line (or several separated by ';'), '#' starts a comment, `name:` defines a
 * label. All diagnostics are collected (up to 20) with 1-based line numbers, so an editor or the
 * AI Editor can show every problem at once. See docs/UWPROCESSOR.md for the full language.
 */
class UWPROCESSOR_API FUWProcAssembler
{
public:
	/** @return true when the program assembled without errors (OutErrors empty). */
	static bool Assemble(const FString& Source, FUWProcProgram& OutProgram, TArray<FUWProcError>& OutErrors);

	/** Convenience: first error as "line N: message", or empty on success. */
	static FString AssembleWithMessage(const FString& Source, FUWProcProgram& OutProgram);

	/** Reconstructs a canonical listing (one instruction per line, labels resolved to indices). */
	static FString Disassemble(const FUWProcProgram& Program);
};
