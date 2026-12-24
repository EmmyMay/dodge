// Level 2's snow and ice, and the Ice Skates: see DodgeSurface.h. All of the tuning is the four presets below and the
// ice patch table under them.
#include "DodgeSurface.h"

#include "Misc/CommandLine.h"

namespace
{
	FDodgeFooting MakeWood()
	{
		// The character's own settings (ADodgeCharacter's constructor): level 1 is exactly as it was.
		return FDodgeFooting();
	}

	FDodgeFooting MakeSnow()
	{
		// Packed snow: let go at a run and he skids about 0.6 m (wood: 0.25 m); turns carry a little momentum but the
		// steering still answers at once. Slides, rolls and the duck go about 35% farther and glide out at the end.
		FDodgeFooting Snow;
		Snow.GroundFriction = 3.5f;
		Snow.BrakingDeceleration = 1400.f;
		Snow.AccelerationScale = 0.85f;
		Snow.RotationRate = 720.f;
		Snow.GroundMoveTravel = 1.35f;
		Snow.GroundMoveTime = 1.1f;
		Snow.TailStart = 0.6f;
		Snow.TailFloor = 0.55f;
		Snow.GlideTravel = 1.1f;
		Snow.LandingSkid = 22.f;
		Snow.Spray = 1.f;
		return Snow;
	}

	FDodgeFooting MakeIce()
	{
		// The glossy patches: about 1.15 m to stop from a run, slides go 60% farther, turns drift.
		FDodgeFooting Ice;
		Ice.GroundFriction = 2.f;
		Ice.BrakingDeceleration = 700.f;
		Ice.AccelerationScale = 0.7f;
		Ice.RotationRate = 600.f;
		Ice.GroundMoveTravel = 1.6f;
		Ice.GroundMoveTime = 1.15f;
		Ice.TailStart = 0.5f;
		Ice.TailFloor = 0.65f;
		Ice.GlideTravel = 1.3f;
		Ice.LandingSkid = 40.f;
		Ice.Spray = 0.6f; // Ice throws up less powder than snow; the spray is mostly glittering chips.
		return Ice;
	}

	FDodgeFooting MakeSkates()
	{
		// On blades: 1.6x his run, long carving turns (the body leans into them, see ADodgeCharacter::UpdateLean),
		// slides and spins become long ice carves.
		FDodgeFooting Skates;
		Skates.GroundFriction = 3.f;
		Skates.BrakingDeceleration = 1000.f;
		Skates.AccelerationScale = 0.9f;
		Skates.RotationRate = 480.f;
		Skates.RunScale = 1.6f;
		Skates.GroundMoveTravel = 1.6f;
		Skates.GroundMoveTime = 1.15f;
		Skates.TailStart = 0.5f;
		Skates.TailFloor = 0.7f;
		Skates.GlideTravel = 1.3f;
		Skates.LandingSkid = 35.f;
		Skates.Spray = 0.8f;
		return Skates;
	}

	/** Level 2's ice patches (cm, the arena's centre at 0,0; the camera looks along +X). Clear of his start at the
	 *  centre (3 m), of the throwers' pedestals (radius 12.5 m, 4 m clear) and of each other. */
	const DodgeFooting::FIceShape IcePatchShapes[] = {
		// Front right, as the camera sees it.
		{ { 480.f, 520.f }, { 150.f, 100.f }, 30.f, 0.12f, 0.3f },
		{ { 590.f, 610.f }, { 95.f, 70.f }, -10.f, 0.15f, 1.7f },
		{ { 375.f, 445.f }, { 80.f, 60.f }, 50.f, 0.12f, 2.9f },
		// Near left, close to the camera.
		{ { -450.f, -560.f }, { 160.f, 95.f }, -25.f, 0.12f, 4.1f },
		{ { -325.f, -640.f }, { 90.f, 65.f }, 15.f, 0.14f, 5.3f },
		{ { -565.f, -480.f }, { 85.f, 60.f }, -60.f, 0.1f, 0.9f },
		// Far left.
		{ { 650.f, -420.f }, { 120.f, 80.f }, 75.f, 0.13f, 2.2f },
		{ { 705.f, -315.f }, { 70.f, 55.f }, 20.f, 0.15f, 3.3f },
		// Near right.
		{ { -620.f, 380.f }, { 130.f, 90.f }, 5.f, 0.12f, 6.f },
		{ { -515.f, 470.f }, { 80.f, 60.f }, 40.f, 0.12f, 1.1f },
	};

	/** How far inside the edge the ice is at full strength, cm (so the change underfoot is not a step). */
	constexpr float IceEdgeSoftness = 20.f;

	float Tail(const FDodgeFooting& Footing, float T)
	{
		if (Footing.TailStart >= 1.f || T <= Footing.TailStart)
		{
			return 1.f;
		}
		const float Through = FMath::Clamp((T - Footing.TailStart) / (1.f - Footing.TailStart), 0.f, 1.f);
		return FMath::Lerp(1.f, Footing.TailFloor, FMath::SmoothStep(0.f, 1.f, Through));
	}
}

FDodgeFooting FDodgeFooting::Blend(const FDodgeFooting& A, const FDodgeFooting& B, float Alpha)
{
	if (Alpha <= 0.f)
	{
		return A;
	}
	if (Alpha >= 1.f)
	{
		return B;
	}
	FDodgeFooting Out;
	Out.GroundFriction = FMath::Lerp(A.GroundFriction, B.GroundFriction, Alpha);
	Out.BrakingDeceleration = FMath::Lerp(A.BrakingDeceleration, B.BrakingDeceleration, Alpha);
	Out.AccelerationScale = FMath::Lerp(A.AccelerationScale, B.AccelerationScale, Alpha);
	Out.RotationRate = FMath::Lerp(A.RotationRate, B.RotationRate, Alpha);
	Out.RunScale = FMath::Lerp(A.RunScale, B.RunScale, Alpha);
	Out.GroundMoveTravel = FMath::Lerp(A.GroundMoveTravel, B.GroundMoveTravel, Alpha);
	Out.GroundMoveTime = FMath::Lerp(A.GroundMoveTime, B.GroundMoveTime, Alpha);
	Out.TailStart = FMath::Lerp(A.TailStart, B.TailStart, Alpha);
	Out.TailFloor = FMath::Lerp(A.TailFloor, B.TailFloor, Alpha);
	Out.GlideTravel = FMath::Lerp(A.GlideTravel, B.GlideTravel, Alpha);
	Out.LandingSkid = FMath::Lerp(A.LandingSkid, B.LandingSkid, Alpha);
	Out.Spray = FMath::Lerp(A.Spray, B.Spray, Alpha);
	return Out;
}

namespace DodgeFooting
{
	const FDodgeFooting& Wood() { static const FDodgeFooting Footing = MakeWood(); return Footing; }
	const FDodgeFooting& Snow() { static const FDodgeFooting Footing = MakeSnow(); return Footing; }
	const FDodgeFooting& Ice() { static const FDodgeFooting Footing = MakeIce(); return Footing; }
	const FDodgeFooting& Skates() { static const FDodgeFooting Footing = MakeSkates(); return Footing; }

	FDodgeFooting For(int32 Level, const FVector& Feet, bool bSkating)
	{
		if (bSkating)
		{
			return Skates();
		}
		if (Level != 2)
		{
			return Wood();
		}
		return FDodgeFooting::Blend(Snow(), Ice(), IceAt(Feet));
	}

	TConstArrayView<FIceShape> IceShapes()
	{
		return MakeArrayView(IcePatchShapes);
	}

	float ShapeRadius(const FIceShape& Shape, float LocalAngle)
	{
		const float C = FMath::Cos(LocalAngle) / Shape.Radii.X;
		const float S = FMath::Sin(LocalAngle) / Shape.Radii.Y;
		const float Ellipse = 1.f / FMath::Sqrt(C * C + S * S);
		const float Wobble = 1.f + Shape.Wobble * (0.6f * FMath::Sin(3.f * LocalAngle + Shape.Phase)
			+ 0.4f * FMath::Sin(5.f * LocalAngle + 2.1f * Shape.Phase));
		return Ellipse * Wobble;
	}

	float IceAt(const FVector& Location)
	{
		// -DodgeFootingIce (lab measurements): the whole of level 2 is ice.
		static const bool bAllIce = FCommandLine::Get() && FCString::Stristr(FCommandLine::Get(), TEXT("-DodgeFootingIce")) != nullptr;
		if (bAllIce)
		{
			return 1.f;
		}
		float Best = 0.f;
		for (const FIceShape& Shape : IcePatchShapes)
		{
			const FVector2D Offset(Location.X - Shape.Centre.X, Location.Y - Shape.Centre.Y);
			const float Reach = FMath::Max(Shape.Radii.X, Shape.Radii.Y) * (1.f + Shape.Wobble);
			if (Offset.SizeSquared() > Reach * Reach)
			{
				continue;
			}
			const float Yaw = FMath::DegreesToRadians(Shape.YawDegrees);
			const FVector2D Local(Offset.X * FMath::Cos(Yaw) + Offset.Y * FMath::Sin(Yaw),
				-Offset.X * FMath::Sin(Yaw) + Offset.Y * FMath::Cos(Yaw));
			const float Edge = ShapeRadius(Shape, FMath::Atan2(Local.Y, Local.X));
			Best = FMath::Max(Best, FMath::Clamp((Edge - Local.Size()) / IceEdgeSoftness, 0.f, 1.f));
			if (Best >= 1.f)
			{
				break;
			}
		}
		return Best;
	}

	float GroundMoveSpeedScale(const FDodgeFooting& Footing, float TimeScale, float T, float StartSpeed, float EndSpeed)
	{
		if (Footing.GroundMoveTravel == 1.f && TimeScale == 1.f && Footing.TailStart >= 1.f)
		{
			return 1.f;
		}
		// The tail's share of the move's distance, weighted by the move's own speed profile.
		constexpr int32 Samples = 32;
		float Plain = 0.f;
		float Tailed = 0.f;
		for (int32 Index = 0; Index < Samples; ++Index)
		{
			const float At = (Index + 0.5f) / Samples;
			const float Speed = FMath::Lerp(StartSpeed, EndSpeed, At);
			Plain += Speed;
			Tailed += Speed * Tail(Footing, At);
		}
		const float Mean = Plain > 0.f ? Tailed / Plain : 1.f;
		return Footing.GroundMoveTravel / FMath::Max(TimeScale * Mean, 0.05f) * Tail(Footing, T);
	}

	float StopDistance(const FDodgeFooting& Footing, float Speed)
	{
		// CharacterMovement brakes by 2 x friction x speed + BrakingDeceleration (BrakingFrictionFactor 2).
		const float A = 2.f * Footing.GroundFriction;
		const float B = Footing.BrakingDeceleration;
		if (Speed <= 0.f)
		{
			return 0.f;
		}
		if (A <= KINDA_SMALL_NUMBER)
		{
			return B > 0.f ? Speed * Speed / (2.f * B) : BIG_NUMBER;
		}
		return Speed / A - (B / (A * A)) * FMath::Loge(1.f + A * Speed / FMath::Max(B, 1.f));
	}

	void RunSelfTest(int32& Checks, TArray<FString>& Failures)
	{
		auto Check = [&Checks, &Failures](bool bOk, const FString& What)
		{
			++Checks;
			if (!bOk)
			{
				Failures.Add(What);
			}
		};
		// Level 1 is exactly the character's own movement, wherever he stands.
		const FDodgeFooting L1 = For(1, FVector(480.f, 520.f, 100.f), false);
		Check(L1.GroundFriction == 8.f && L1.BrakingDeceleration == 4000.f && L1.AccelerationScale == 1.f && L1.RotationRate == 900.f
			&& L1.RunScale == 1.f && L1.GroundMoveTravel == 1.f && L1.GroundMoveTime == 1.f && L1.GlideTravel == 1.f
			&& L1.Spray == 0.f, TEXT("footing: level 1 is not the plain footing"));
		Check(GroundMoveSpeedScale(L1, 1.f, 0.9f, 1300.f, 550.f) == 1.f, TEXT("footing: level 1 changes a slide's speed"));
		// Level 2: snow skids farther than wood, ice farther still; slides go farther on both.
		const FDodgeFooting L2 = For(2, FVector::ZeroVector, false);
		const FDodgeFooting OnIce = For(2, FVector(IcePatchShapes[0].Centre, 100.f), false);
		const float WoodStop = StopDistance(L1, 750.f);
		const float SnowStop = StopDistance(L2, 750.f);
		const float IceStop = StopDistance(OnIce, 750.f);
		Check(FMath::IsNearlyEqual(WoodStop, 25.f, 3.f), FString::Printf(TEXT("footing: wood stop %.0f cm, want 25"), WoodStop));
		Check(SnowStop > WoodStop + 25.f && SnowStop < WoodStop + 55.f,
			FString::Printf(TEXT("footing: snow stop %.0f cm, want 0.3-0.5 m more than wood's %.0f"), SnowStop, WoodStop));
		Check(IceStop > SnowStop * 1.5f, FString::Printf(TEXT("footing: ice stop %.0f cm is not well past snow's %.0f"), IceStop, SnowStop));
		Check(IceAt(FVector::ZeroVector) == 0.f && IceAt(FVector(IcePatchShapes[0].Centre, 0.f)) == 1.f,
			TEXT("footing: the ice patches are not where the table says"));
		// The ground move's speed curve covers exactly its travel scale (integrated as the move would run it).
		for (const FDodgeFooting* Footing : { &L2, &OnIce, &Skates() })
		{
			float Base = 0.f;
			float Scaled = 0.f;
			constexpr int32 Steps = 200;
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const float T = (Step + 0.5f) / Steps;
				const float Speed = FMath::Lerp(1300.f, 550.f, T);
				Base += Speed;
				Scaled += Speed * GroundMoveSpeedScale(*Footing, Footing->GroundMoveTime, T, 1300.f, 550.f) * Footing->GroundMoveTime;
			}
			const float Ratio = Scaled / Base;
			Check(FMath::IsNearlyEqual(Ratio, Footing->GroundMoveTravel, 0.02f),
				FString::Printf(TEXT("footing: a slide covers %.2fx, want %.2fx"), Ratio, Footing->GroundMoveTravel));
		}
		Check(L2.GroundMoveTravel >= 1.3f && L2.GroundMoveTravel <= 1.4f, TEXT("footing: snow slides are not 30-40% longer"));
		// The skates: faster, slicker, on any floor of level 2 (the patches make no odds).
		const FDodgeFooting OnSkates = For(2, FVector(IcePatchShapes[0].Centre, 100.f), true);
		Check(OnSkates.RunScale >= 1.5f && OnSkates.RunScale <= 1.7f && OnSkates.GroundFriction < L1.GroundFriction,
			TEXT("footing: the skates are not 1.5-1.7x run on a slick footing"));
		Check(MaxCombinedRunScale > OnSkates.RunScale && MaxCombinedRunScale < OnSkates.RunScale * 1.36f,
			TEXT("footing: the skates with Super Speed are not capped"));
	}
}
