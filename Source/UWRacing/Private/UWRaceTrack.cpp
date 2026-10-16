// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceTrack.h"

#include "Components/BoxComponent.h"
#include "Components/SplineComponent.h"
#include "UWRacingModule.h"

// ---------------------------------------------------------------------------------------------
// AUWRaceCheckpoint
// ---------------------------------------------------------------------------------------------

AUWRaceCheckpoint::AUWRaceCheckpoint()
{
	PrimaryActorTick.bCanEverTick = false;
	Gate = CreateDefaultSubobject<UBoxComponent>(TEXT("Gate"));
	Gate->SetBoxExtent(FVector(100.0f, 1500.0f, 500.0f));
	// Purely a designer handle (see class comment): no overlaps, no blocking.
	Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Gate->SetGenerateOverlapEvents(false);
	SetRootComponent(Gate);
}

float AUWRaceCheckpoint::GetHalfWidth() const
{
	return Gate ? static_cast<float>(Gate->GetScaledBoxExtent().Y) : 1500.0f;
}

// ---------------------------------------------------------------------------------------------
// AUWRaceTrack
// ---------------------------------------------------------------------------------------------

AUWRaceTrack::AUWRaceTrack()
{
	PrimaryActorTick.bCanEverTick = false;

	TrackSpline = CreateDefaultSubobject<USplineComponent>(TEXT("TrackSpline"));
	SetRootComponent(TrackSpline);
	TrackSpline->SetClosedLoop(true);

	RacingLine = CreateDefaultSubobject<USplineComponent>(TEXT("RacingLine"));
	RacingLine->SetupAttachment(TrackSpline);
	RacingLine->ClearSplinePoints(true);
}

void AUWRaceTrack::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (TrackSpline && TrackSpline->IsClosedLoop() != bClosedLoop)
	{
		TrackSpline->SetClosedLoop(bClosedLoop);
	}
}

void AUWRaceTrack::SetTrackPoints(const TArray<FVector>& WorldPoints, bool bInClosedLoop)
{
	if (!TrackSpline || WorldPoints.Num() < 2)
	{
		UE_LOG(LogUWRacing, Warning, TEXT("SetTrackPoints on %s needs at least two points."), *GetName());
		return;
	}
	bClosedLoop = bInClosedLoop;
	TrackSpline->ClearSplinePoints(false);
	for (const FVector& P : WorldPoints)
	{
		TrackSpline->AddSplinePoint(P, ESplineCoordinateSpace::World, false);
	}
	TrackSpline->SetClosedLoop(bClosedLoop, false);
	TrackSpline->UpdateSpline();
}

float AUWRaceTrack::GetTrackLength() const
{
	return TrackSpline ? TrackSpline->GetSplineLength() : 0.0f;
}

FUWRaceGateSet AUWRaceTrack::BuildGateSet() const
{
	const float Length = GetTrackLength();
	if (PlacedCheckpoints.IsEmpty())
	{
		return FUWRaceGateSet::MakeEvenlySpaced(Length, NumGeneratedCheckpoints, bClosedLoop, GateHalfWidth);
	}

	TArray<const AUWRaceCheckpoint*> Sorted;
	for (const AUWRaceCheckpoint* CP : PlacedCheckpoints)
	{
		if (CP)
		{
			Sorted.Add(CP);
		}
	}
	Sorted.StableSort([](const AUWRaceCheckpoint& A, const AUWRaceCheckpoint& B) { return A.OrderIndex < B.OrderIndex; });

	FUWRaceGateSet Set;
	Set.TrackLength = Length;
	Set.bClosedLoop = bClosedLoop;
	Set.DefaultHalfWidth = GateHalfWidth;
	Set.Distances.Add(0.0f);
	Set.HalfWidths.Add(GateHalfWidth);

	// Ignore gates closer than this to their neighbour: two gates at the same distance would
	// have to be crossed in the same instant, and a gate sitting on the start line duplicates it.
	constexpr float MinGateSpacing = 10.0f;
	for (const AUWRaceCheckpoint* CP : Sorted)
	{
		float Dist = 0.0f, Lateral = 0.0f;
		FVector Dir;
		ProjectLocation(CP->GetActorLocation(), Dist, Lateral, Dir);
		if (Dist <= Set.Distances.Last() + MinGateSpacing || Dist >= Length - MinGateSpacing)
		{
			UE_LOG(LogUWRacing, Warning,
				TEXT("Checkpoint %s (order %d) at track distance %.0f is out of order or on the start line; skipped."),
				*CP->GetName(), CP->OrderIndex, Dist);
			continue;
		}
		Set.Distances.Add(Dist);
		Set.HalfWidths.Add(CP->GetHalfWidth());
	}

	if (!bClosedLoop)
	{
		Set.Distances.Add(Length);
		Set.HalfWidths.Add(GateHalfWidth);
	}
	else if (Set.Distances.Num() < 2)
	{
		// Every placed gate was rejected; a loop with only its start line would count a lap
		// for driving backwards over it, so fall back to generated gates.
		return FUWRaceGateSet::MakeEvenlySpaced(Length, NumGeneratedCheckpoints, bClosedLoop, GateHalfWidth);
	}
	return Set;
}

void AUWRaceTrack::ProjectLocation(const FVector& WorldLocation, float& OutDistance, float& OutLateral, FVector& OutDirection) const
{
	OutDistance = 0.0f;
	OutLateral = 0.0f;
	OutDirection = FVector::ForwardVector;
	if (!TrackSpline || TrackSpline->GetNumberOfSplinePoints() < 2)
	{
		return;
	}
	const float Key = TrackSpline->FindInputKeyClosestToWorldLocation(WorldLocation);
	OutDistance = NormaliseDistance(TrackSpline->GetDistanceAlongSplineAtSplineInputKey(Key));

	const FVector OnLine = TrackSpline->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::World);
	FVector Dir = TrackSpline->GetDirectionAtSplineInputKey(Key, ESplineCoordinateSpace::World);
	Dir.Z = 0.0;
	OutDirection = Dir.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);

	const FVector Right = FVector::CrossProduct(FVector::UpVector, OutDirection);
	FVector Offset = WorldLocation - OnLine;
	Offset.Z = 0.0;
	OutLateral = static_cast<float>(FVector::DotProduct(Offset, Right));
}

FVector AUWRaceTrack::GetLocationAtDistance(float Distance) const
{
	return TrackSpline ? TrackSpline->GetLocationAtDistanceAlongSpline(NormaliseDistance(Distance), ESplineCoordinateSpace::World) : GetActorLocation();
}

FVector AUWRaceTrack::GetDirectionAtDistance(float Distance) const
{
	return TrackSpline ? TrackSpline->GetDirectionAtDistanceAlongSpline(NormaliseDistance(Distance), ESplineCoordinateSpace::World) : GetActorForwardVector();
}

float AUWRaceTrack::NormaliseDistance(float Distance) const
{
	const float L = GetTrackLength();
	if (L <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}
	if (bClosedLoop)
	{
		float D = FMath::Fmod(Distance, L);
		if (D < 0.0f)
		{
			D += L;
		}
		return D;
	}
	return FMath::Clamp(Distance, 0.0f, L);
}

FTransform AUWRaceTrack::GetGridTransform(int32 SlotIndex) const
{
	SlotIndex = FMath::Max(SlotIndex, 0);
	if (GridSlots.IsValidIndex(SlotIndex))
	{
		return GridSlots[SlotIndex] * GetActorTransform();
	}

	const int32 Columns = FMath::Max(GridColumns, 1);
	const int32 Row = SlotIndex / Columns;
	const int32 Column = SlotIndex % Columns;

	// Loop: rows go back from the start line (distance wraps below L). Point-to-point: the
	// track cannot extend before distance 0, so the grid is laid out after it with the pole
	// PointToPointGridRows rows up the road and the last row nearest the start.
	const float Stagger = (Column % 2) * 0.5f * GridRowSpacing;
	float Distance;
	if (bClosedLoop)
	{
		Distance = -(GridStartOffset + Row * GridRowSpacing + Stagger);
	}
	else
	{
		const int32 Rows = FMath::Max(PointToPointGridRows, 1);
		const int32 ClampedRow = FMath::Min(Row, Rows - 1);
		Distance = FMath::Max(GridStartOffset + (Rows - 1 - ClampedRow) * GridRowSpacing + 0.5f * GridRowSpacing - Stagger, 0.0f);
	}

	const FVector Dir = GetDirectionAtDistance(Distance).GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir);
	const float Centered = (Column - 0.5f * (Columns - 1)) * GridColumnSpacing;
	// Alternate columns are staggered half a row (above) so cars do not start door to door.

	const FVector Location = GetLocationAtDistance(Distance) + Right * Centered;
	return FTransform(Dir.Rotation(), Location);
}

USplineComponent* AUWRaceTrack::GetAIRacingLine() const
{
	return RacingLine && RacingLine->GetNumberOfSplinePoints() >= 2 ? RacingLine.Get() : TrackSpline.Get();
}
