// Trailer recordings: the autopilot (see DodgeAutopilot.h). Development only: without -DodgeAutopilot every entry point
// returns at once and the game plays exactly as before.

#include "DodgeAutopilot.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHUD.h"
#include "DodgeIcicle.h"
#include "DodgeLauncher.h"
#include "DodgePickup.h"
#include "DodgePlayerController.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "DodgeSettings.h"
#include "DodgeVictory.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "UnrealClient.h"

namespace
{
	// ---- The body, as the game tests hits on it (ADodgeCharacter::GetBodyParts): the hidden mannequin's bones ----
	constexpr int32 NumBones = 18;
	const TCHAR* const BoneNames[NumBones] = {
		TEXT("pelvis"), TEXT("spine_03"), TEXT("neck_01"), TEXT("head"),
		TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l"),
		TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r"),
	};
	// The hit capsules are the game's own (ADodgeCharacter::GetBodyPartBones), as pairs of indices into BoneNames.
	constexpr int32 NumParts = 13;
	struct FPartDef { int32 A = 0; int32 B = 0; float Radius = 0.f; float Extend = 0.f; };
	const FPartDef* GetPartDefs()
	{
		static FPartDef Defs[NumParts];
		static bool bBuilt = false;
		if (!bBuilt)
		{
			bBuilt = true;
			auto Find = [](FName Name)
			{
				for (int32 Bone = 0; Bone < NumBones; ++Bone)
				{
					if (Name == FName(BoneNames[Bone]))
					{
						return Bone;
					}
				}
				ensureMsgf(false, TEXT("Dodge autopilot: body bone %s is not in its bone list"), *Name.ToString());
				return 0;
			};
			const TConstArrayView<ADodgeCharacter::FBodyPartBones> Table = ADodgeCharacter::GetBodyPartBones();
			ensureMsgf(Table.Num() == NumParts, TEXT("Dodge autopilot: the body has %d parts, the autopilot expects %d"), Table.Num(), NumParts);
			for (int32 Index = 0; Index < NumParts && Index < Table.Num(); ++Index)
			{
				Defs[Index] = { Find(Table[Index].From), Find(Table[Index].To), Table[Index].Radius, Table[Index].Extend };
			}
		}
		return Defs;
	}

	// ---- The moves the autopilot can do ----
	enum EVar : int32
	{
		VRoll, VSlide, VEscape, VCartwheel, VButterfly, VHurricane, VCrescent, VFlipKick, VHopBack,
		VSomF, VSomB, VSomR, VSomL, VTwist, VFlickF, VFlickB, VFlickR, VFlickL, VJump, VJumpFlipF, VJumpFlipB,
		// The standing dodges (23 Dec 2026): the feet stay put (the glides go 1.4 m side-on).
		VStandSwayL, VStandSwayR, VStandGlideL, VStandGlideR, VStandLean, VStandDuck, VStandHop, VStandWeave,
		VarCount
	};
	struct FVarSpec
	{
		const TCHAR* Name;
		bool bDirFrame; // Turned to the way asked for (else it keeps the body's facing).
		bool bAddV0;    // Keeps the speed he had (a jump).
		float Showy;    // How good it looks.
		bool bLow;      // A ground move: the short cooldown after it.
	};
	const FVarSpec Specs[VarCount] = {
		{ TEXT("roll"), true, false, 0.45f, true }, { TEXT("slide"), true, false, 0.55f, true },
		{ TEXT("escape"), false, false, 0.4f, true }, { TEXT("cartwheel"), true, false, 0.7f, false },
		{ TEXT("butterfly"), true, false, 0.9f, true }, { TEXT("hurricane"), true, false, 1.f, false },
		{ TEXT("crescent"), true, false, 0.75f, false }, { TEXT("flipkick"), true, false, 0.9f, false },
		{ TEXT("hopback"), true, false, 0.5f, false },
		{ TEXT("somf"), false, false, 0.75f, false }, { TEXT("somb"), false, false, 0.75f, false },
		{ TEXT("somr"), false, false, 0.7f, false }, { TEXT("soml"), false, false, 0.7f, false },
		{ TEXT("twist"), false, false, 0.7f, false },
		{ TEXT("flickf"), false, false, 0.85f, false }, { TEXT("flickb"), false, false, 0.85f, false },
		{ TEXT("flickr"), false, false, 0.8f, false }, { TEXT("flickl"), false, false, 0.8f, false },
		{ TEXT("jump"), false, true, 0.25f, false }, { TEXT("jumpflipf"), false, true, 0.65f, false },
		{ TEXT("jumpflipb"), false, true, 0.65f, false },
		{ TEXT("standswayl"), false, false, 0.6f, false }, { TEXT("standswayr"), false, false, 0.6f, false },
		{ TEXT("standglidel"), false, false, 0.75f, false }, { TEXT("standglider"), false, false, 0.75f, false },
		{ TEXT("standlean"), false, false, 0.9f, false }, { TEXT("standduck"), false, false, 0.6f, false },
		{ TEXT("standhop"), false, false, 0.65f, false }, { TEXT("standweave"), false, false, 0.8f, false },
	};

	/** His run, as the plans predict it: the plain floor's (750 cm/s, 4000 cm/s^2), or on level 2 and the Ice Skates the
	 *  character movement's own (snow is a touch slower to get going; the skates run 1.6x). Set each tick. */
	float RunSpeed = 750.f;
	float RunAccel = 4000.f;
	constexpr float FrameDt = 1.f / 60.f;
	constexpr float ProjectileMargin = 10.f; // cm clear of the bones: the visible jacket is a little bigger.
	constexpr float IcicleMargin = 16.f;
	constexpr float ArenaLimit = 1000.f;     // Stay inside this radius (the ninjas' pedestals stand at 1250).

	struct FPoseTable
	{
		TArray<FVector> P; // [frame * NumBones + bone], relative to (start X, start Y, floor), facing +X.
		int32 Count = 0;
		float Duration() const { return Count / 60.f; }
	};

	struct FThreat
	{
		bool bIcicle = false;
		FVector P = FVector::ZeroVector;
		FVector V = FVector::ZeroVector;
		float R = 0.f;
		float Impact = 0.f; // Icicles: seconds until it lands.
	};

	/** Where the body will be: one candidate. Var -1 is "no move": keep running RunDir (zero: stop). */
	struct FPlan
	{
		int32 Var = -1;
		float Delay = 0.f;
		FVector Dir = FVector::ZeroVector;
		FVector RunDir = FVector::ZeroVector;
		float Yaw = 0.f;
		// Results.
		float Clearance = 1.e6f; // The worst threat's gap minus its margin.
		float MainGap = 1.e6f;   // The closest weapon's gap.
		float Score = -1.e6f;
		bool bInBounds = true;
		bool bPassesPickup = false;
	};

	struct FTrack
	{
		FVector Last = FVector::ZeroVector;
		float Best = 1.e6f;
		bool bHas = false;
		int32 Type = 0;
		uint64 BestFrame = 0;
	};

	struct FAutopilot
	{
		bool bInit = false;
		bool bCalibrate = false;
		bool bCard = false;
		bool bDirect = false;
		/** -DodgeAutopilotSkates: Ice Skates are dropped in front of him early in each wave of level 2. */
		bool bSkates = false;
		bool SkatesDropped[3] = { false, false, false };
		float LastSkates = 0.f;
		/**
		 * -DodgeTrailerIce (level 2, for the clips): the skates dropped early in each wave, and while he has them he
		 * carves a slalom round the arena between dodges, likes the moves that score CARVE, and plants for a hockey stop
		 * as they run out. -DodgeTrailerStand: he likes the standing dodges (for a stretch of stand-dodge footage).
		 */
		bool bIce = false;
		bool bStandBias = false;
		bool bSkatingNow = false;
		bool bHockeyDone = false;
		double HockeyUntil = -1.0;
		/** -DodgeTrailerCamera=N: the camera style for the take (EDodgeCameraStyle; -1 keeps the default). */
		int32 CameraStyle = -1;
		bool bCameraSet = false;
		int32 Level = 1;
		FString TablePath;
		FString LogDir;
		float RecordAt = -1.f;
		int32 RecordFrames = -1;
		float Warmup = 6.f;

		TUniquePtr<FArchive> SoundLog;
		TUniquePtr<FArchive> FrameLog;
		TUniquePtr<FArchive> PilotLog;

		float Clock = 0.f;          // Real seconds since the first tick.
		bool bRoundStarted = false;
		bool bRecording = false;
		bool bRecordDone = false;
		int32 RecIndex = 0;
		uint64 RecStartFrame = 0;
		float QuitIn = -1.f;
		float AfterVictory = -1.f;
		bool bCardStarted = false;
		int32 CardFrames = 0;

		TArray<FPoseTable> Tables;
		TArray<int32> BoneIndex;

		// The move in progress.
		bool bActive = false;
		int32 ActiveVar = -1;
		double ActiveStart = 0.0;
		FVector ActiveRef = FVector::ZeroVector;
		float ActiveYaw = 0.f;
		FVector ActiveV0 = FVector::ZeroVector;
		FVector Correction = FVector::ZeroVector;
		double PendingFlipAt = -1.0;
		bool bPendingFlipForward = false;
		double CooldownUntil = 0.0;
		double LastMoveEnd = 0.0;
		double LastMoveStart = -100.0;
		int32 History[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
		double VarRefusedUntil[VarCount] = {};
		FVector SteerOverride = FVector::ZeroVector;
		double SteerOverrideUntil = -1.0;

		// Directed extras.
		bool DirectDone[4] = { false, false, false, false };

		// The trailer (-DodgeTrailerPowers, -DodgeTrailerBeauty, -DodgeTrailerLogoOnly, -DodgeTrailerCleanHUD).
		struct FTrailerDrop { int32 Wave = 0; float At = 0.f; EDodgePower Power = EDodgePower::Shield; bool bDone = false; };
		TArray<FTrailerDrop> TrailerDrops;
		bool bTrailerPowers = false;
		int32 BeautyFrames = 0;
		bool bLogoOnly = false;
		bool bCleanHUD = false;
		bool bCallouts = false;
		bool bAttractStarted = false;
		/** -DodgeTrailerCamStyle=pitch:arm:fov:yaw:aim: a custom camera style for the take (over the settings' style). */
		bool bCustomCam = false;
		FDodgeCameraStyleInfo CustomCam;
		/** -DodgeTrailerOrbit=pitch:arm:fov:yaw:degrees per second:aim (card mode's beauty frames): a slow orbit. */
		bool bOrbit = false;
		float Orbit[6] = {};

		// The music's last logged state.
		float MusicVol[8] = {};
		float MusicMuffle = 0.f;
		float MusicLowPass = 20000.f;

		TMap<TWeakObjectPtr<AActor>, FTrack> Tracks;
		TMap<TWeakObjectPtr<AActor>, float> IcicleLogged;

		// Calibration.
		int32 CalVar = -1;
		float CalT = -1.f;
		int32 CalPhase = 0;
		FVector CalRef = FVector::ZeroVector;
		FPoseTable CalTable;
		bool bCalFlipDone = false;
		float CalSettle = 0.f;
	};

	FAutopilot& Pilot()
	{
		static FAutopilot Instance;
		return Instance;
	}

	void WriteLine(TUniquePtr<FArchive>& Ar, const FString& Line)
	{
		if (Ar)
		{
			FTCHARToUTF8 Utf8(*(Line + TEXT("\n")));
			Ar->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
		}
	}

	TUniquePtr<FArchive> OpenLog(const FString& Dir, const TCHAR* Name, const TCHAR* Header)
	{
		TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileWriter(*(Dir / Name)));
		WriteLine(Ar, Header);
		return Ar;
	}

	void CloseLogs()
	{
		FAutopilot& A = Pilot();
		for (TUniquePtr<FArchive>* Ar : { &A.SoundLog, &A.FrameLog, &A.PilotLog })
		{
			if (*Ar)
			{
				(*Ar)->Flush();
				(*Ar)->Close();
				Ar->Reset();
			}
		}
	}

	void InitPilot()
	{
		FAutopilot& A = Pilot();
		if (A.bInit)
		{
			return;
		}
		A.bInit = true;
		const TCHAR* Cmd = FCommandLine::Get();
		A.bCalibrate = FParse::Param(Cmd, TEXT("DodgeAutopilotCalibrate"));
		A.bCard = FParse::Param(Cmd, TEXT("DodgeTrailerCard"));
		A.bDirect = FParse::Param(Cmd, TEXT("DodgeTrailerDirect"));
		A.bSkates = FParse::Param(Cmd, TEXT("DodgeAutopilotSkates"));
		A.bIce = FParse::Param(Cmd, TEXT("DodgeTrailerIce"));
		A.bStandBias = FParse::Param(Cmd, TEXT("DodgeTrailerStand"));
		FParse::Value(Cmd, TEXT("DodgeTrailerCamera="), A.CameraStyle);
		A.bCleanHUD = FParse::Param(Cmd, TEXT("DodgeTrailerCleanHUD"));
		A.bCallouts = FParse::Param(Cmd, TEXT("DodgeTrailerCallouts"));
		A.bLogoOnly = FParse::Param(Cmd, TEXT("DodgeTrailerLogoOnly"));
		FParse::Value(Cmd, TEXT("DodgeTrailerBeauty="), A.BeautyFrames);
		{
			FString OrbitSpec;
			if (FParse::Value(Cmd, TEXT("DodgeTrailerOrbit="), OrbitSpec, false))
			{
				TArray<FString> Bits;
				OrbitSpec.ParseIntoArray(Bits, TEXT(":"));
				if (Bits.Num() >= 6)
				{
					A.bOrbit = true;
					for (int32 Index = 0; Index < 6; ++Index)
					{
						A.Orbit[Index] = FCString::Atof(*Bits[Index]);
					}
				}
			}
		}
		{
			FString Cam;
			if (FParse::Value(Cmd, TEXT("DodgeTrailerCamStyle="), Cam, false))
			{
				TArray<FString> Bits;
				Cam.ParseIntoArray(Bits, TEXT(":"));
				if (Bits.Num() >= 5)
				{
					A.bCustomCam = true;
					A.CustomCam = UDodgeSettingsSubsystem::GetCameraStyle(EDodgeCameraStyle::Cinematic);
					A.CustomCam.Pitch = FCString::Atof(*Bits[0]);
					A.CustomCam.Arm = FCString::Atof(*Bits[1]);
					A.CustomCam.FOV = FCString::Atof(*Bits[2]);
					A.CustomCam.Yaw = FCString::Atof(*Bits[3]);
					A.CustomCam.AimHeight = FCString::Atof(*Bits[4]);
				}
			}
		}
		{
			// -DodgeTrailerPowers=wave:seconds:power,... (wave from 1).
			FString List;
			if (FParse::Value(Cmd, TEXT("DodgeTrailerPowers="), List, false))
			{
				A.bTrailerPowers = true;
				struct FName2Power { const TCHAR* Name; EDodgePower Power; };
				const FName2Power Names[] = { { TEXT("clone"), EDodgePower::ShadowClone }, { TEXT("kick"), EDodgePower::KickBack },
					{ TEXT("speed"), EDodgePower::SuperSpeed }, { TEXT("thunder"), EDodgePower::ThunderClap },
					{ TEXT("cloud"), EDodgePower::CloudStep }, { TEXT("still"), EDodgePower::StillWater },
					{ TEXT("shield"), EDodgePower::Shield }, { TEXT("skates"), EDodgePower::IceSkates } };
				TArray<FString> Entries;
				List.ParseIntoArray(Entries, TEXT(","));
				for (const FString& Entry : Entries)
				{
					TArray<FString> Bits;
					Entry.ParseIntoArray(Bits, TEXT(":"));
					if (Bits.Num() != 3)
					{
						continue;
					}
					for (const FName2Power& Known : Names)
					{
						if (Bits[2] == Known.Name)
						{
							FAutopilot::FTrailerDrop& Drop = A.TrailerDrops.AddDefaulted_GetRef();
							Drop.Wave = FCString::Atoi(*Bits[0]) - 1;
							Drop.At = FCString::Atof(*Bits[1]);
							Drop.Power = Known.Power;
						}
					}
				}
				UE_LOG(LogTemp, Display, TEXT("DodgeAutopilot: %d trailer power drops"), A.TrailerDrops.Num());
			}
		}
		FParse::Value(Cmd, TEXT("DodgeAutopilotTable="), A.TablePath);
		if (!FParse::Value(Cmd, TEXT("DodgeLogDir="), A.LogDir))
		{
			A.LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Autopilot"));
		}
		FParse::Value(Cmd, TEXT("DodgeRecordAt="), A.RecordAt);
		FParse::Value(Cmd, TEXT("DodgeRecordFrames="), A.RecordFrames);
		FParse::Value(Cmd, TEXT("DodgeWarmup="), A.Warmup);
		if (A.bCard)
		{
			A.RecordAt = 0.f;
		}
		IFileManager::Get().MakeDirectory(*A.LogDir, true);
		A.SoundLog = OpenLog(A.LogDir, TEXT("sounds.csv"),
			TEXT("frame,rec,asset,volume,pitch,is3d,x,y,z,camx,camy,camz,camyaw,dilation"));
		A.FrameLog = OpenLog(A.LogDir, TEXT("frames.csv"),
			TEXT("frame,rec,time,dilation,dodgecam,victoryage,phase,wave,survival,score,mult,lives,move,falling,bed,pulse,koto,drums,tension,calm,muffle,lowpass,x,y"));
		A.PilotLog = OpenLog(A.LogDir, TEXT("autopilot.csv"), TEXT("frame,rec,time,event,a,b,c,d"));

		// The pose table.
		if (!A.bCalibrate && !A.TablePath.IsEmpty())
		{
			TArray<FString> Lines;
			if (FFileHelper::LoadFileToStringArray(Lines, *A.TablePath))
			{
				A.Tables.SetNum(VarCount);
				int32 Current = -1;
				for (const FString& Line : Lines)
				{
					if (Line.StartsWith(TEXT("V ")))
					{
						TArray<FString> Bits;
						Line.ParseIntoArray(Bits, TEXT(" "));
						Current = -1;
						for (int32 Var = 0; Var < VarCount; ++Var)
						{
							if (Bits.Num() > 1 && Bits[1] == Specs[Var].Name)
							{
								Current = Var;
							}
						}
						continue;
					}
					if (Current < 0)
					{
						continue;
					}
					TArray<FString> Nums;
					Line.ParseIntoArray(Nums, TEXT(","));
					if (Nums.Num() != NumBones * 3)
					{
						continue;
					}
					for (int32 Bone = 0; Bone < NumBones; ++Bone)
					{
						A.Tables[Current].P.Add(FVector(FCString::Atof(*Nums[Bone * 3]), FCString::Atof(*Nums[Bone * 3 + 1]),
							FCString::Atof(*Nums[Bone * 3 + 2])));
					}
					++A.Tables[Current].Count;
				}
			}
			int32 Loaded = 0;
			for (const FPoseTable& Table : A.Tables)
			{
				Loaded += Table.Count > 1 ? 1 : 0;
			}
			UE_LOG(LogTemp, Display, TEXT("DodgeAutopilot: %d of %d move tables loaded from %s"), Loaded, static_cast<int32>(VarCount), *A.TablePath);
		}
	}

	double WorldNow(const UWorld* World)
	{
		return World ? World->GetTimeSeconds() : 0.0;
	}

	/** The body's bone points now, relative to (actor X, actor Y, floor) and turned so +X is Yaw. */
	bool LivePoints(ADodgeCharacter* Dodger, float Yaw, FVector* Out)
	{
		FAutopilot& A = Pilot();
		const USkeletalMeshComponent* Body = Dodger->GetMesh();
		if (!Body || !Body->GetSkeletalMeshAsset())
		{
			return false;
		}
		if (A.BoneIndex.Num() != NumBones)
		{
			A.BoneIndex.Reset();
			for (const TCHAR* Name : BoneNames)
			{
				A.BoneIndex.Add(Body->GetBoneIndex(FName(Name)));
			}
		}
		const FVector Loc = Dodger->GetActorLocation();
		const FVector Ref(Loc.X, Loc.Y, DodgeArena::FloorTopZ);
		const FRotator Unturn(0.f, -Yaw, 0.f);
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			const FVector World = A.BoneIndex[Bone] == INDEX_NONE ? Loc : Body->GetBoneTransform(A.BoneIndex[Bone]).GetLocation();
			Out[Bone] = Unturn.RotateVector(World - Ref);
		}
		return true;
	}

	void TablePoints(const FPoseTable& Table, float T, FVector* Out)
	{
		const float F = FMath::Clamp(T * 60.f, 0.f, FMath::Max(Table.Count - 1.001f, 0.f));
		const int32 I = FMath::FloorToInt(F);
		const int32 J = FMath::Min(I + 1, Table.Count - 1);
		const float Alpha = F - I;
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			Out[Bone] = FMath::Lerp(Table.P[I * NumBones + Bone], Table.P[J * NumBones + Bone], Alpha);
		}
	}

	/** Running toward Dir * RunSpeed from V0: the offset after T seconds, and the velocity then. */
	FVector RunOffset(const FVector& V0, const FVector& Dir, float T, FVector* OutVelocity = nullptr)
	{
		const FVector V1 = Dir * RunSpeed;
		const FVector DV = V1 - V0;
		const float Reach = DV.Size() / RunAccel;
		if (T < Reach && Reach > 0.f)
		{
			const FVector Acc = DV / Reach;
			if (OutVelocity) { *OutVelocity = V0 + Acc * T; }
			return V0 * T + 0.5f * Acc * T * T;
		}
		if (OutVelocity) { *OutVelocity = V1; }
		return V0 * Reach + 0.5f * DV * Reach + V1 * (T - Reach);
	}

	/** Everything the plans start from. */
	struct FState
	{
		FVector Ref = FVector::ZeroVector; // (x, y, floor)
		FVector Vel = FVector::ZeroVector; // horizontal
		float Yaw = 0.f;
		FVector Live[NumBones];
		bool bActive = false;
		float ActiveT = 0.f;
		TArray<FVector> Pickups;
	};

	/** The body's world points at time T for a plan. */
	void PlanPoints(const FState& S, const FPlan& Plan, float T, FVector* Out)
	{
		FAutopilot& A = Pilot();
		const bool bMove = Plan.Var >= 0 && T >= Plan.Delay && A.Tables.IsValidIndex(Plan.Var) && A.Tables[Plan.Var].Count > 1;
		if (!bMove)
		{
			if (S.bActive && A.Tables.IsValidIndex(A.ActiveVar) && A.Tables[A.ActiveVar].Count > 1)
			{
				TablePoints(A.Tables[A.ActiveVar], S.ActiveT + T, Out);
				const FRotator Turn(0.f, A.ActiveYaw, 0.f);
				const FVector Drift = A.ActiveV0 * (S.ActiveT + T);
				for (int32 Bone = 0; Bone < NumBones; ++Bone)
				{
					Out[Bone] = A.ActiveRef + Turn.RotateVector(Out[Bone]) + Drift + A.Correction;
				}
				return;
			}
			const FVector Offset = RunOffset(S.Vel, Plan.RunDir, T);
			const FRotator Turn(0.f, S.Yaw, 0.f);
			for (int32 Bone = 0; Bone < NumBones; ++Bone)
			{
				Out[Bone] = S.Ref + Offset + Turn.RotateVector(S.Live[Bone]);
			}
			return;
		}
		FVector V0;
		const FVector Start = S.Ref + RunOffset(S.Vel, Plan.RunDir, Plan.Delay, &V0);
		const float Tau = T - Plan.Delay;
		TablePoints(A.Tables[Plan.Var], Tau, Out);
		const FRotator Turn(0.f, Plan.Yaw, 0.f);
		const FVector Drift = Specs[Plan.Var].bAddV0 ? V0 * Tau : FVector::ZeroVector;
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			Out[Bone] = Start + Turn.RotateVector(Out[Bone]) + Drift;
		}
	}

	struct FSeg { FVector A; FVector B; float R; };

	void BuildParts(const FVector* Points, FSeg* Out)
	{
		const FPartDef* PartDefs = GetPartDefs();
		for (int32 Index = 0; Index < NumParts; ++Index)
		{
			const FPartDef& Def = PartDefs[Index];
			FVector PA = Points[Def.A];
			FVector PB = Points[Def.B];
			if (Def.Extend > 0.f)
			{
				PB += (PB - PA).GetSafeNormal() * Def.Extend;
			}
			Out[Index] = { PA, PB, Def.Radius };
		}
	}

	float GapToPoint(const FSeg* Parts, const FVector& C, float R)
	{
		float Best = 1.e6f;
		for (int32 Index = 0; Index < NumParts; ++Index)
		{
			const FVector Closest = FMath::ClosestPointOnSegment(C, Parts[Index].A, Parts[Index].B);
			Best = FMath::Min(Best, FVector::Dist(C, Closest) - Parts[Index].R - R);
		}
		return Best;
	}

	float GapToSegment(const FSeg* Parts, const FVector& A, const FVector& B, float R)
	{
		float Best = 1.e6f;
		for (int32 Index = 0; Index < NumParts; ++Index)
		{
			FVector OnPath, OnBody;
			FMath::SegmentDistToSegmentSafe(A, B, Parts[Index].A, Parts[Index].B, OnPath, OnBody);
			Best = FMath::Min(Best, FVector::Dist(OnPath, OnBody) - Parts[Index].R - R);
		}
		return Best;
	}

	float PlanHorizon(const FPlan& Plan)
	{
		FAutopilot& A = Pilot();
		if (Plan.Var < 0 || !A.Tables.IsValidIndex(Plan.Var))
		{
			return 0.9f;
		}
		return FMath::Min(Plan.Delay + A.Tables[Plan.Var].Duration() + 0.25f, 2.1f);
	}

	void EvaluatePlan(const FState& S, const TArray<FThreat>& Threats, FPlan& Plan)
	{
		const float Horizon = PlanHorizon(Plan);
		const int32 Steps = FMath::CeilToInt(Horizon / FrameDt);
		FVector Points[NumBones];
		FSeg Parts[NumParts];
		Plan.Clearance = 1.e6f;
		Plan.MainGap = 1.e6f;
		Plan.bInBounds = true;
		Plan.bPassesPickup = false;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float T0 = Step * FrameDt;
			const float T1 = T0 + FrameDt;
			PlanPoints(S, Plan, T0 + 0.5f * FrameDt, Points);
			const FVector Pelvis = Points[0];
			if (FVector::Dist2D(Pelvis, FVector::ZeroVector) > ArenaLimit)
			{
				Plan.bInBounds = false;
			}
			for (const FVector& Pickup : S.Pickups)
			{
				Plan.bPassesPickup |= FVector::Dist2D(Pelvis, Pickup) < 90.f;
			}
			bool bBuilt = false;
			for (const FThreat& Threat : Threats)
			{
				if (Threat.bIcicle)
				{
					if (Threat.Impact >= T0 && Threat.Impact < T1)
					{
						if (!bBuilt) { BuildParts(Points, Parts); bBuilt = true; }
						float Gap = 1.e6f;
						for (const float Height : { 18.f, 55.f, 92.f, 130.f })
						{
							Gap = FMath::Min(Gap, GapToPoint(Parts, Threat.P + FVector(0.f, 0.f, Height), Threat.R));
						}
						Plan.Clearance = FMath::Min(Plan.Clearance, Gap - IcicleMargin);
					}
					continue;
				}
				const FVector PA = Threat.P + Threat.V * T0;
				const FVector PB = Threat.P + Threat.V * T1;
				if (FMath::PointDistToSegment(Pelvis, PA, PB) > 230.f + Threat.R)
				{
					continue;
				}
				if (!bBuilt) { BuildParts(Points, Parts); bBuilt = true; }
				const float Gap = GapToSegment(Parts, PA, PB, Threat.R);
				Plan.Clearance = FMath::Min(Plan.Clearance, Gap - ProjectileMargin);
				Plan.MainGap = FMath::Min(Plan.MainGap, Gap);
			}
		}
	}

	FString VarName(int32 Var)
	{
		return Var >= 0 && Var < VarCount ? FString(Specs[Var].Name) : FString(TEXT("run"));
	}

	/** Starts a move. Returns false if the character refused it. */
	bool Perform(ADodgeCharacter* Dodger, int32 Var, const FVector& Dir)
	{
		FAutopilot& A = Pilot();
		const FVector F = Dodger->GetActorForwardVector().GetSafeNormal2D();
		const FVector R = Dodger->GetActorRightVector().GetSafeNormal2D();
		UCharacterMovementComponent* Move = Dodger->GetCharacterMovement();
		auto Jump = [Dodger, Move]()
		{
			if (Move->IsFalling())
			{
				return false;
			}
			const bool bGroundMove = Dodger->IsInGroundMove();
			Dodger->JumpOrFlip(FVector::ZeroVector);
			Dodger->StopJumping();
			if (!bGroundMove)
			{
				// No one holds the jump button: launch by hand (as the animation lab does).
				Dodger->LaunchCharacter(FVector(0.f, 0.f, Move->JumpZVelocity), false, true);
			}
			return true;
		};
		switch (Var)
		{
		case VRoll: return Dodger->TryRoll(Dir);
		case VSlide: return Dodger->TrySlide(Dir);
		case VEscape: return Dodger->TryEscape();
		case VCartwheel: return Dodger->TryCartwheel(Dir);
		case VButterfly: return Dodger->TryCombo(EDodgeCombo::Butterfly, Dir);
		case VHurricane: return Dodger->TryCombo(EDodgeCombo::Hurricane, Dir);
		case VCrescent: return Dodger->TryCombo(EDodgeCombo::Crescent, Dir);
		case VFlipKick: return Dodger->TryCombo(EDodgeCombo::FlipKick, Dir);
		case VHopBack: return Dodger->TryCombo(EDodgeCombo::HopBack, Dir);
		case VSomF: return Dodger->TryCorkscrew(F);
		case VSomB: return Dodger->TryCorkscrew(-F);
		case VSomR: return Dodger->TryCorkscrew(R);
		case VSomL: return Dodger->TryCorkscrew(-R);
		case VTwist: return Dodger->TryCorkscrew(FVector::ZeroVector);
		case VFlickF: return Dodger->TryFlick(F);
		case VFlickB: return Dodger->TryFlick(-F);
		case VFlickR: return Dodger->TryFlick(R);
		case VFlickL: return Dodger->TryFlick(-R);
		case VJump: return Jump();
		case VJumpFlipF:
		case VJumpFlipB:
			if (!Jump())
			{
				return false;
			}
			A.PendingFlipAt = WorldNow(Dodger->GetWorld()) + 0.22;
			A.bPendingFlipForward = Var == VJumpFlipF;
			return true;
		// The standing dodges against his facing (the glides run their full length: no one holds the stick).
		case VStandSwayL: return Dodger->TryStandDodge(EDodgeStand::SwayLeft);
		case VStandSwayR: return Dodger->TryStandDodge(EDodgeStand::SwayRight);
		case VStandGlideL: return Dodger->TryStandDodge(EDodgeStand::GlideLeft, true);
		case VStandGlideR: return Dodger->TryStandDodge(EDodgeStand::GlideRight, true);
		case VStandLean: return Dodger->TryStandDodge(EDodgeStand::LeanBack);
		case VStandDuck: return Dodger->TryStandDodge(EDodgeStand::Duck);
		case VStandHop: return Dodger->TryStandDodge(EDodgeStand::Hop);
		case VStandWeave: return Dodger->TryStandDodge(EDodgeStand::LowWeave);
		default: return false;
		}
	}

	/** The yaw a plan's table is turned by. */
	float PlanYaw(int32 Var, const FVector& Dir, float FacingYaw)
	{
		return Specs[Var].bDirFrame ? Dir.Rotation().Yaw : FacingYaw;
	}

	// ---- Calibration: every move once, its bones saved frame by frame ----------------------------------------------
	void TickCalibrate(ADodgePlayerController* Controller, ADodgeCharacter* Dodger)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger->GetWorld();
		Dodger->SetGodMode(true);
		if (A.Clock < A.Warmup)
		{
			return;
		}
		if (A.CalVar < 0)
		{
			A.CalVar = 0;
			A.CalPhase = 0;
			A.CalSettle = 0.f;
			A.Tables.SetNum(VarCount);
		}
		if (A.CalVar >= VarCount)
		{
			if (A.QuitIn < 0.f)
			{
				FString Out;
				for (int32 Var = 0; Var < VarCount; ++Var)
				{
					Out += FString::Printf(TEXT("V %s %d\n"), Specs[Var].Name, A.Tables[Var].Count);
					for (int32 Frame = 0; Frame < A.Tables[Var].Count; ++Frame)
					{
						for (int32 Bone = 0; Bone < NumBones; ++Bone)
						{
							const FVector& P = A.Tables[Var].P[Frame * NumBones + Bone];
							Out += FString::Printf(TEXT("%s%.2f,%.2f,%.2f"), Bone ? TEXT(",") : TEXT(""), P.X, P.Y, P.Z);
						}
						Out += TEXT("\n");
					}
				}
				FFileHelper::SaveStringToFile(Out, *A.TablePath);
				UE_LOG(LogTemp, Display, TEXT("DodgeAutopilot: calibration written to %s"), *A.TablePath);
				A.QuitIn = 0.3f;
			}
			return;
		}
		UCharacterMovementComponent* Move = Dodger->GetCharacterMovement();
		if (A.CalPhase == 0)
		{
			// Back to the middle, facing +X, standing still.
			if (!Dodger->IsPerformingMove() && !Move->IsFalling() && !Dodger->bIsCrouched)
			{
				A.CalSettle += FrameDt;
				if (A.CalSettle < 0.05f)
				{
					const FVector Loc = Dodger->GetActorLocation();
					Dodger->SetActorLocation(FVector(0.f, 0.f, Loc.Z), false, nullptr, ETeleportType::TeleportPhysics);
					Dodger->SetActorRotation(FRotator::ZeroRotator);
					Move->StopMovementImmediately();
				}
				if (A.CalSettle > 0.9f)
				{
					A.CalPhase = 1;
				}
			}
			return;
		}
		if (A.CalPhase == 1)
		{
			const FVector Loc = Dodger->GetActorLocation();
			A.CalRef = FVector(Loc.X, Loc.Y, DodgeArena::FloorTopZ);
			A.CalTable = FPoseTable();
			A.CalT = 0.f;
			A.bCalFlipDone = false;
			A.PendingFlipAt = -1.0;
			const bool bOk = Perform(Dodger, A.CalVar, FVector::ForwardVector);
			UE_LOG(LogTemp, Display, TEXT("DodgeAutopilot: calibrating %s (%s)"), Specs[A.CalVar].Name, bOk ? TEXT("started") : TEXT("REFUSED"));
			A.CalPhase = 2;
		}
		// Record this frame (the move starts animating this frame).
		FVector Points[NumBones];
		if (LivePoints(Dodger, 0.f, Points))
		{
			const FVector Loc = Dodger->GetActorLocation();
			const FVector Shift(Loc.X - A.CalRef.X, Loc.Y - A.CalRef.Y, 0.f);
			for (int32 Bone = 0; Bone < NumBones; ++Bone)
			{
				A.CalTable.P.Add(Points[Bone] + Shift);
			}
			++A.CalTable.Count;
		}
		if (A.PendingFlipAt > 0.0 && WorldNow(World) >= A.PendingFlipAt)
		{
			A.PendingFlipAt = -1.0;
			Dodger->JumpOrFlip(A.bPendingFlipForward ? Dodger->GetActorForwardVector() : FVector::ZeroVector);
		}
		A.CalT += FrameDt;
		const bool bDone = (A.CalT > 0.35f && !Dodger->IsPerformingMove() && !Move->IsFalling() && A.PendingFlipAt < 0.0) || A.CalT > 2.4f;
		if (bDone)
		{
			// Keep 0.15 s of the recovery, then the table ends (the last frame is held after).
			static float Tail = 0.f;
			Tail += FrameDt;
			if (Tail >= 0.15f)
			{
				Tail = 0.f;
				A.Tables[A.CalVar] = A.CalTable;
				UE_LOG(LogTemp, Display, TEXT("DodgeAutopilot: %s %d frames, ends %.0f,%.0f"), Specs[A.CalVar].Name, A.CalTable.Count,
					A.CalTable.P.Last().X, A.CalTable.P.Last().Y);
				++A.CalVar;
				A.CalPhase = 0;
				A.CalSettle = 0.f;
			}
		}
	}

	// ---- Playing ------------------------------------------------------------------------------------------------
	void LogPilot(const UWorld* World, const FString& Event, const FString& Rest)
	{
		FAutopilot& A = Pilot();
		WriteLine(A.PilotLog, FString::Printf(TEXT("%llu,%d,%.3f,%s,%s"), static_cast<unsigned long long>(GFrameCounter),
			A.bRecording ? A.RecIndex : -1, WorldNow(World), *Event, *Rest));
	}

	void TrackWeapons(ADodgeCharacter* Dodger)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger->GetWorld();
		for (TActorIterator<ADodgeProjectile> It(World); It; ++It)
		{
			ADodgeProjectile* Weapon = *It;
			FTrack& Track = A.Tracks.FindOrAdd(Weapon);
			const FVector Here = Weapon->GetActorLocation();
			if (!Track.bHas)
			{
				Track.bHas = true;
				Track.Last = Here;
				Track.Type = static_cast<int32>(Weapon->GetType());
			}
			if (Weapon->IsIncoming())
			{
				for (int32 Step = 1; Step <= 4; ++Step)
				{
					const float Gap = Dodger->GetGapToSphere(FMath::Lerp(Track.Last, Here, Step / 4.f), ADodgeProjectile::GetRadius(Weapon->GetType()));
					if (Gap < Track.Best)
					{
						Track.Best = Gap;
						Track.BestFrame = GFrameCounter;
					}
				}
			}
			Track.Last = Here;
		}
		for (auto It = A.Tracks.CreateIterator(); It; ++It)
		{
			ADodgeProjectile* Weapon = Cast<ADodgeProjectile>(It.Key().Get());
			if (!Weapon || !Weapon->IsIncoming())
			{
				if (It.Value().Best < 300.f)
				{
					LogPilot(World, TEXT("pass"), FString::Printf(TEXT("%d,%.1f,%llu,%d"), It.Value().Type, It.Value().Best,
						static_cast<unsigned long long>(It.Value().BestFrame), Weapon && Weapon->IsReturned() ? 1 : 0));
				}
				It.RemoveCurrent();
			}
		}
		for (TActorIterator<ADodgeIcicle> It(World); It; ++It)
		{
			ADodgeIcicle* Icicle = *It;
			if (Icicle->GetSecondsToLand() < FrameDt * 1.5f && !A.IcicleLogged.Contains(Icicle))
			{
				A.IcicleLogged.Add(Icicle, 0.f);
				LogPilot(World, TEXT("icicle"), FString::Printf(TEXT("%.1f,%.0f,%.0f,0"),
					ADodgeIcicle::GetGapToBurst(Dodger, Icicle->GetTarget(), Icicle->GetRingRadius()), Icicle->GetTarget().X, Icicle->GetTarget().Y));
			}
		}
	}

	void GatherState(ADodgeCharacter* Dodger, FState& S)
	{
		FAutopilot& A = Pilot();
		const FVector Loc = Dodger->GetActorLocation();
		S.Ref = FVector(Loc.X, Loc.Y, DodgeArena::FloorTopZ);
		S.Vel = Dodger->GetVelocity() * FVector(1.f, 1.f, 0.f);
		S.Yaw = Dodger->GetActorRotation().Yaw;
		LivePoints(Dodger, S.Yaw, S.Live);
		S.bActive = A.bActive;
		S.ActiveT = static_cast<float>(WorldNow(Dodger->GetWorld()) - A.ActiveStart);
		for (TActorIterator<ADodgePickup> It(Dodger->GetWorld()); It; ++It)
		{
			// -DodgeTrailerStand leaves the power-ups be (their auras would cover the body the stand dodges show off), and
			// -DodgeTrailerIce all but the skates.
			bool bWanted = !A.bStandBias && (!A.bIce || It->GetPower() == EDodgePower::IceSkates);
			if (A.bTrailerPowers)
			{
				// The trailer's take: only the power-ups it drops on cue (a stray Focus Surge or Shield would tint him).
				bWanted = A.TrailerDrops.ContainsByPredicate([&It](const FAutopilot::FTrailerDrop& Drop) { return Drop.Power == It->GetPower(); });
			}
			if (It->GetTimeLeftFraction() > 0.12f && bWanted)
			{
				S.Pickups.Add(It->GetActorLocation());
			}
		}
	}

	void GatherThreats(ADodgeCharacter* Dodger, bool bIgnoreWeapons, TArray<FThreat>& Out)
	{
		UWorld* World = Dodger->GetWorld();
		const ADodgeGameMode* GameMode = World->GetAuthGameMode<ADodgeGameMode>();
		if (!bIgnoreWeapons && GameMode)
		{
			// The game mode's registry, not a walk over every actor. A weapon held by Still Water has no velocity,
			// so it is planned round as the standing obstacle it is.
			for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
			{
				const ADodgeProjectile* Weapon = Entry.Get();
				if (!Weapon || !Weapon->IsIncoming())
				{
					continue;
				}
				FThreat& Threat = Out.AddDefaulted_GetRef();
				Threat.P = Weapon->GetActorLocation();
				Threat.V = Weapon->GetVelocity();
				Threat.R = ADodgeProjectile::GetRadius(Weapon->GetType());
			}
		}
		for (TActorIterator<ADodgeIcicle> It(World); It; ++It)
		{
			const float Left = It->GetSecondsToLand();
			if (Left <= 0.f)
			{
				continue;
			}
			FThreat& Threat = Out.AddDefaulted_GetRef();
			Threat.bIcicle = true;
			Threat.P = It->GetTarget();
			Threat.R = It->GetRingRadius();
			// Game time runs at the world's speed (a dodge moment slows the fall and him alike).
			Threat.Impact = Left;
		}
	}

	float ScorePlan(const FPlan& Plan, int32 Charging)
	{
		FAutopilot& A = Pilot();
		float Score = Plan.Var >= 0 ? Specs[Plan.Var].Showy : (Plan.RunDir.IsNearlyZero() ? 0.f : 0.05f);
		if (Plan.MainGap < 45.f && Plan.MainGap >= ProjectileMargin)
		{
			Score += 0.45f; // A perfect dodge (and maybe bullet time).
		}
		else if (Plan.MainGap < 90.f)
		{
			Score += 0.15f;
		}
		if (Plan.bPassesPickup)
		{
			Score += 0.35f;
		}
		if (Plan.Var >= 0 && A.bIce && A.bSkatingNow)
		{
			// The clips' skates: the slide, the roll and the moonwalk glide carve along the ice (CARVE).
			const bool bCarve = Plan.Var == VSlide || Plan.Var == VRoll || Plan.Var == VStandGlideL || Plan.Var == VStandGlideR;
			Score += bCarve ? 0.45f : 0.f;
		}
		else if (Plan.Var >= 0 && A.bIce && A.Level == 2 && (Plan.Var == VSlide || Plan.Var == VRoll))
		{
			// Off the skates: the slides and rolls that run on over the snow, a spray ahead of them.
			Score += 0.35f;
		}
		if (Plan.Var >= VStandSwayL && A.bStandBias)
		{
			// The clips' stand-dodge stretch: the feet stay planted (the glides a little less: they are the safest pick).
			Score += Plan.Var == VStandGlideL || Plan.Var == VStandGlideR ? 0.4f : 0.6f;
		}
		if (Plan.Var >= 0)
		{
			// Variety: not the same move twice running, and fewer of what he has done most lately.
			Score -= A.History[0] == Plan.Var ? 0.35f : 0.f;
			for (const int32 Done : A.History)
			{
				Score -= Done == Plan.Var ? 0.1f : 0.f;
			}
			const float Duration = A.Tables.IsValidIndex(Plan.Var) ? A.Tables[Plan.Var].Duration() : 1.f;
			Score -= 0.12f * FMath::Max(0.f, Duration - 1.f) * Charging;
			if (A.Level >= 2 && Charging > 0)
			{
				// The pass throws faster and more often: a long move started now is still running when the next
				// weapon arrives, so keep to short ones while a ninja is winding up.
				Score -= 0.9f * FMath::Max(0.f, Duration - 0.85f) * Charging;
			}
		}
		return Score;
	}

	void BuildCandidates(const FState& S, const TArray<FThreat>& Threats, float Delay, const FVector& RunDir, bool bMovesOnly,
		TArray<FPlan>& Out, double Now)
	{
		FAutopilot& A = Pilot();
		TArray<FVector, TInlineAllocator<16>> Dirs;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Dirs.Add(FRotator(0.f, Index * 45.f, 0.f).Vector());
		}
		// Across the nearest weapon's path, both ways; and toward the middle.
		float Nearest = 1.e6f;
		const FThreat* Main = nullptr;
		for (const FThreat& Threat : Threats)
		{
			const float D = Threat.bIcicle ? Threat.Impact * 1000.f : FVector::Dist2D(Threat.P, S.Ref);
			if (D < Nearest)
			{
				Nearest = D;
				Main = &Threat;
			}
		}
		if (Main)
		{
			const FVector Across = Main->bIcicle ? (S.Ref - Main->P).GetSafeNormal2D()
				: FVector::CrossProduct(FVector::UpVector, Main->V.GetSafeNormal2D());
			if (!Across.IsNearlyZero())
			{
				Dirs.Add(Across);
				Dirs.Add(-Across);
			}
		}
		if (S.Ref.Size2D() > 150.f)
		{
			Dirs.Add((-S.Ref).GetSafeNormal2D());
		}
		for (const FVector& Pickup : S.Pickups)
		{
			Dirs.Add((Pickup - S.Ref).GetSafeNormal2D());
		}
		for (int32 Var = 0; Var < VarCount; ++Var)
		{
			if (!A.Tables.IsValidIndex(Var) || A.Tables[Var].Count < 2 || Now < A.VarRefusedUntil[Var])
			{
				continue;
			}
			if (Specs[Var].bDirFrame)
			{
				for (const FVector& Dir : Dirs)
				{
					FPlan Plan;
					Plan.Var = Var;
					Plan.Delay = Delay;
					Plan.Dir = Dir;
					Plan.RunDir = RunDir;
					Plan.Yaw = PlanYaw(Var, Dir, S.Yaw);
					Out.Add(Plan);
				}
			}
			else
			{
				FPlan Plan;
				Plan.Var = Var;
				Plan.Delay = Delay;
				Plan.RunDir = RunDir;
				Plan.Yaw = S.Yaw;
				Out.Add(Plan);
			}
		}
		if (!bMovesOnly && Delay == 0.f)
		{
			for (int32 Index = 0; Index < 8; ++Index)
			{
				FPlan Plan;
				Plan.RunDir = Dirs[Index];
				Out.Add(Plan);
			}
			FPlan Stop;
			Out.Add(Stop);
		}
	}

	const FPlan* PickBest(const FState& S, const TArray<FThreat>& Threats, TArray<FPlan>& Plans, int32 Charging, bool bAllowInvalid)
	{
		const FPlan* Best = nullptr;
		const FPlan* LeastBad = nullptr;
		for (FPlan& Plan : Plans)
		{
			EvaluatePlan(S, Threats, Plan);
			if (!Plan.bInBounds)
			{
				continue;
			}
			if (!LeastBad || Plan.Clearance > LeastBad->Clearance)
			{
				LeastBad = &Plan;
			}
			if (Plan.Clearance < 0.f)
			{
				continue;
			}
			Plan.Score = ScorePlan(Plan, Charging);
			if (!Best || Plan.Score > Best->Score)
			{
				Best = &Plan;
			}
		}
		return Best ? Best : (bAllowInvalid ? LeastBad : nullptr);
	}

	void StartPlan(ADodgeCharacter* Dodger, const FState& S, const FPlan& Plan, const TCHAR* Why, float ContinueClearance)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger->GetWorld();
		const double Now = WorldNow(World);
		if (Plan.Var < 0)
		{
			A.SteerOverride = Plan.RunDir;
			A.SteerOverrideUntil = Now + 0.5;
			LogPilot(World, TEXT("run"), FString::Printf(TEXT("%s,%.0f,%.1f,%.1f"), Why, Plan.RunDir.Rotation().Yaw, Plan.Clearance, ContinueClearance));
			return;
		}
		const bool bOk = Perform(Dodger, Plan.Var, Plan.Dir);
		if (!bOk)
		{
			A.VarRefusedUntil[Plan.Var] = Now + 0.1;
			LogPilot(World, TEXT("refused"), FString::Printf(TEXT("%s,%s,0,0"), Specs[Plan.Var].Name, Why));
			return;
		}
		A.bActive = true;
		A.ActiveVar = Plan.Var;
		A.ActiveStart = Now;
		A.ActiveRef = S.Ref;
		A.ActiveYaw = PlanYaw(Plan.Var, Plan.Dir, S.Yaw);
		A.ActiveV0 = Specs[Plan.Var].bAddV0 ? S.Vel : FVector::ZeroVector;
		A.Correction = FVector::ZeroVector;
		A.LastMoveStart = Now;
		for (int32 Index = UE_ARRAY_COUNT(A.History) - 1; Index > 0; --Index)
		{
			A.History[Index] = A.History[Index - 1];
		}
		A.History[0] = Plan.Var;
		A.SteerOverrideUntil = -1.0;
		LogPilot(World, TEXT("move"), FString::Printf(TEXT("%s,%s,%.1f,%.1f"), Specs[Plan.Var].Name, Why, Plan.Clearance, Plan.MainGap));
	}

	void UpdateActive(ADodgeCharacter* Dodger)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger->GetWorld();
		const double Now = WorldNow(World);
		if (A.PendingFlipAt > 0.0 && Now >= A.PendingFlipAt)
		{
			A.PendingFlipAt = -1.0;
			Dodger->JumpOrFlip(A.bPendingFlipForward ? Dodger->GetActorForwardVector() : FVector::ZeroVector);
		}
		if (!A.bActive)
		{
			return;
		}
		const float T = static_cast<float>(Now - A.ActiveStart);
		const bool bTableKnown = A.Tables.IsValidIndex(A.ActiveVar) && A.Tables[A.ActiveVar].Count > 1;
		// Keep the prediction on the body: how far the real pelvis is from the table's.
		if (bTableKnown)
		{
			FVector Table[NumBones];
			TablePoints(A.Tables[A.ActiveVar], T, Table);
			const FVector Predicted = A.ActiveRef + FRotator(0.f, A.ActiveYaw, 0.f).RotateVector(Table[0]) + A.ActiveV0 * T;
			const FVector Actual = Dodger->GetMesh()->GetBoneTransform(A.BoneIndex.IsValidIndex(0) ? A.BoneIndex[0] : 0).GetLocation();
			A.Correction = Actual - Predicted;
		}
		const float Length = bTableKnown ? A.Tables[A.ActiveVar].Duration() : 1.f;
		if (T > 0.2f && !Dodger->IsPerformingMove() && !Dodger->GetCharacterMovement()->IsFalling() && A.PendingFlipAt < 0.0
			&& (T > Length - 0.2f || T > 0.5f))
		{
			A.bActive = false;
			A.LastMoveEnd = Now;
			A.CooldownUntil = Now + (Specs[A.ActiveVar].bLow ? 0.24 : 0.06);
		}
	}

	FVector SteerTarget(const FState& S, double Now)
	{
		if (!S.Pickups.IsEmpty())
		{
			const FVector* Nearest = nullptr;
			for (const FVector& Pickup : S.Pickups)
			{
				if (!Nearest || FVector::DistSquared2D(Pickup, S.Ref) < FVector::DistSquared2D(*Nearest, S.Ref))
				{
					Nearest = &Pickup;
				}
			}
			return *Nearest;
		}
		const float Angle = static_cast<float>(Now) * 0.3f;
		return FVector(380.f * FMath::Cos(Angle), 380.f * FMath::Sin(Angle), 0.f);
	}

	// ---- Heroes (25 Dec 2026): Kaede's iaido and Tsuki's rewind step, used as a player would ----

	/** Kaede: holds her stance for a blade she can cut coming in front, and lets go in its last moment. True while it runs. */
	bool TickKaede(ADodgeCharacter* Dodger, const TArray<FThreat>& Threats, bool bFree)
	{
		static double ReadySince = -1.0;
		UWorld* World = Dodger->GetWorld();
		const double Now = WorldNow(World);
		const FVector Body = Dodger->GetActorLocation();
		const float FumaRadius = ADodgeProjectile::GetRadius(EDodgeProjectileType::Fuma);
		// The nearest blade she could cut (if she turned to it), and how soon anything she cannot cut arrives.
		const FThreat* Cut = nullptr;
		float CutSeconds = 1.e6f;
		float Uncuttable = 1.e6f;
		for (const FThreat& Threat : Threats)
		{
			if (Threat.bIcicle)
			{
				if (FVector::Dist2D(Threat.P, Body) < Threat.R + 120.f)
				{
					Uncuttable = FMath::Min(Uncuttable, Threat.Impact);
				}
				continue;
			}
			const float Seconds = ADodgeCharacter::SecondsToBody(Body, Threat.P, Threat.V, Threat.R);
			if (Seconds > 5.f)
			{
				continue;
			}
			// Only one that would really reach her: its line passes within a metre of her.
			const FVector Dir = Threat.V.GetSafeNormal();
			const float Miss = FVector::CrossProduct(Body - Threat.P, Dir).Size();
			if (Miss > 100.f + Threat.R)
			{
				continue;
			}
			if (Threat.R >= FumaRadius - 1.f)
			{
				Uncuttable = FMath::Min(Uncuttable, Seconds);
				continue;
			}
			if (Seconds < CutSeconds)
			{
				CutSeconds = Seconds;
				Cut = &Threat;
			}
		}
		if (Dodger->IsIaidoReady())
		{
			const bool bTooLong = Now - ReadySince > 1.6;
			if (Cut && !bTooLong)
			{
				Dodger->SteerHeroArt((Cut->P - Body).GetSafeNormal2D());
				const FVector Forward = Dodger->GetActorForwardVector();
				const bool bInArc = ADodgeCharacter::IaidoCanCut(Body, Forward, Cut->P, Cut->R, EDodgeProjectileType::Shuriken);
				if (!(bInArc && CutSeconds <= 0.1f))
				{
					Dodger->HoldHeroArt(); // Still holding: release when it is in the arc and all but on her.
				}
				else
				{
					LogPilot(World, TEXT("iaido"), FString::Printf(TEXT("%.2f,%.0f,%d,0"), CutSeconds, FVector::Dist2D(Cut->P, Body),
						Threats.Num()));
					Dodger->ReleaseIaido();
				}
			}
			return true; // Not held: released this frame (no blade left, or held too long).
		}
		if (Dodger->GetCurrentMove() == EDodgeMove::Iaido)
		{
			return true; // Cutting or resheathing.
		}
		if (bFree && Cut && CutSeconds > 0.3f && CutSeconds < 0.8f && Uncuttable > 1.3f)
		{
			Dodger->HoldHeroArt();
			ReadySince = Now;
			LogPilot(World, TEXT("ready"), FString::Printf(TEXT("%.2f,%.0f,%d,0"), CutSeconds, FVector::Dist2D(Cut->P, Body), Threats.Num()));
			return true;
		}
		return false;
	}

	/** Tsuki: with no dodge that works, steps back to where she was if nothing will be there soon. True if she did. */
	bool TryTsukiRewind(ADodgeCharacter* Dodger, const TArray<FThreat>& Threats)
	{
		bool bValid = false;
		const FVector Feet = Dodger->GetRewindTarget(bValid);
		if (!bValid || Dodger->GetHeroArtCooldown01() > 0.f)
		{
			return false;
		}
		const FVector Chest = Feet + FVector(0.f, 0.f, 100.f);
		for (const FThreat& Threat : Threats)
		{
			if (Threat.bIcicle)
			{
				if (Threat.Impact < 0.9f && FVector::Dist2D(Threat.P, Feet) < Threat.R + 70.f)
				{
					return false;
				}
				continue;
			}
			// Its path over the next 0.7 s against where she would stand.
			for (float T = 0.f; T <= 0.7f; T += 0.05f)
			{
				if (FVector::Dist(Threat.P + Threat.V * T, Chest) < Threat.R + 75.f)
				{
					return false;
				}
			}
		}
		if (!Dodger->TryRewind())
		{
			return false;
		}
		LogPilot(Dodger->GetWorld(), TEXT("rewind"), FString::Printf(TEXT("%.0f,%.0f,%d,0"), Feet.X, Feet.Y, Threats.Num()));
		return true;
	}

	void TickPlay(ADodgePlayerController* Controller, ADodgeCharacter* Dodger, ADodgeGameMode* GameMode)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger->GetWorld();
		const double Now = WorldNow(World);
		// God mode, so a mistimed dodge never ends the take; but while the shield is up it is off, so the bubble really
		// blocks a blade (the shield's own effect) rather than letting it pass through.
		Dodger->SetGodMode(!Dodger->HasShield() || GameMode->IsGameOver());

		if (!A.bCameraSet && A.CameraStyle >= 0 && A.CameraStyle < static_cast<int32>(EDodgeCameraStyle::Count))
		{
			// The take's camera style, as the settings page would set it (an autopilot run never saves settings).
			UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(Controller);
			if (Settings && Settings->IsShowcaseRun()) // Never saved: a showcase run's settings stay in memory.
			{
				FDodgeSettingsData Data = Settings->GetData();
				Data.CameraStyle = static_cast<uint8>(A.CameraStyle);
				Settings->SetData(Data);
				A.bCameraSet = true;
			}
		}
		if (A.bCustomCam && A.bRoundStarted && !GameMode->IsGameOver())
		{
			// Held every frame in play, so the settings' style (applied when they change) never takes it back; left alone
			// once the round is over, for the level-clear camera's swing.
			Dodger->ApplyCameraStyle(A.CustomCam);
		}
		if (!A.bRoundStarted)
		{
			if (A.Clock >= A.Warmup)
			{
				A.bRoundStarted = true;
				GameMode->BeginRound();
				LogPilot(World, TEXT("round"), TEXT("0,0,0,0"));
			}
			return;
		}

		TrackWeapons(Dodger);
		UpdateActive(Dodger);

		// Directed extras for the highlights: power-ups dropped where he will run through them.
		if (A.bDirect && GameMode->GetPhase() == EDodgePhase::Wave)
		{
			const float Into = GameMode->GetWave().Seconds - GameMode->GetPhaseTimeLeft();
			struct FDrop { int32 Wave; float At; EDodgePower Power; };
			const FDrop Drops[] = { { 1, 2.f, EDodgePower::ShadowClone }, { 1, 15.f, EDodgePower::KickBack },
				{ 2, 3.f, EDodgePower::KickBack }, { 2, 19.f, EDodgePower::ShadowClone } };
			for (int32 Index = 0; Index < 4; ++Index)
			{
				if (!A.DirectDone[Index] && GameMode->GetWaveIndex() == Drops[Index].Wave && Into >= Drops[Index].At)
				{
					A.DirectDone[Index] = true;
					const FVector Here = Dodger->GetActorLocation();
					FVector Toward = (-Here).GetSafeNormal2D();
					if (Toward.IsNearlyZero())
					{
						Toward = FVector::ForwardVector;
					}
					const FVector Spot = Here + Toward * 300.f;
					GameMode->SpawnShowcasePickup(Drops[Index].Power, FVector(Spot.X, Spot.Y, DodgeArena::FloorTopZ));
					LogPilot(World, TEXT("drop"), FString::Printf(TEXT("%d,%.0f,%.0f,0"), static_cast<int32>(Drops[Index].Power), Spot.X, Spot.Y));
				}
			}
		}

		// -DodgeTrailerPowers: the trailer's power-ups, each dropped in front of him on its cue.
		if (A.bTrailerPowers && GameMode->GetPhase() == EDodgePhase::Wave)
		{
			const float Into = GameMode->GetWave().Seconds - GameMode->GetPhaseTimeLeft();
			for (FAutopilot::FTrailerDrop& Drop : A.TrailerDrops)
			{
				if (!Drop.bDone && GameMode->GetWaveIndex() == Drop.Wave && Into >= Drop.At)
				{
					Drop.bDone = true;
					const FVector Here = Dodger->GetActorLocation();
					FVector Toward = (-Here).GetSafeNormal2D();
					if (Toward.IsNearlyZero())
					{
						Toward = FVector::ForwardVector;
					}
					const FVector Spot = Here + Toward * 260.f;
					GameMode->SpawnShowcasePickup(Drop.Power, FVector(Spot.X, Spot.Y, DodgeArena::FloorTopZ));
					LogPilot(World, TEXT("drop"), FString::Printf(TEXT("%d,%.0f,%.0f,0"), static_cast<int32>(Drop.Power), Spot.X, Spot.Y));
				}
			}
			// Cloud Step: at the top of a leap, one more jump off a puff of cloud.
			const UCharacterMovementComponent* Air = Dodger->GetCharacterMovement();
			if (GameMode->GetCloudJumps() > Dodger->GetCloudStepsUsed() && A.bActive && Air->IsFalling() && Dodger->GetVelocity().Z < 80.f
				&& Now - A.ActiveStart > 0.25 && Dodger->GetActorLocation().Z - DodgeArena::FloorTopZ > 150.f)
			{
				if (Dodger->TryCloudStep(FVector::ZeroVector))
				{
					LogPilot(World, TEXT("cloudstep"), FString::Printf(TEXT("%.0f,%.0f,%.0f,0"), Dodger->GetActorLocation().X,
						Dodger->GetActorLocation().Y, Dodger->GetActorLocation().Z));
				}
			}
		}

		// -DodgeAutopilotSkates: a pair of Ice Skates in front of him early in each wave of level 2, to test them
		// (-DodgeTrailerIce: sooner).
		if ((A.bSkates || A.bIce) && GameMode->GetLevelNumber() == 2 && GameMode->GetPhase() == EDodgePhase::Wave)
		{
			const int32 Wave = GameMode->GetWaveIndex();
			const float Into = GameMode->GetWave().Seconds - GameMode->GetPhaseTimeLeft();
			if (Wave >= 0 && Wave < 3 && !A.SkatesDropped[Wave] && Into >= (A.bIce ? 1.5f : 4.f) && GameMode->GetSkatesRemaining() <= 0.f)
			{
				A.SkatesDropped[Wave] = true;
				const FVector Here = Dodger->GetActorLocation();
				FVector Toward = (-Here).GetSafeNormal2D();
				if (Toward.IsNearlyZero())
				{
					Toward = FVector::ForwardVector;
				}
				const FVector Spot = Here + Toward * 300.f;
				GameMode->SpawnShowcasePickup(EDodgePower::IceSkates, FVector(Spot.X, Spot.Y, DodgeArena::FloorTopZ));
				LogPilot(World, TEXT("drop"), FString::Printf(TEXT("%d,%.0f,%.0f,0"), static_cast<int32>(EDodgePower::IceSkates), Spot.X, Spot.Y));
			}
		}
		// The skates going on and off, for the log.
		{
			const float Skates = GameMode->GetSkatesRemaining();
			if ((Skates > 0.f) != (A.LastSkates > 0.f))
			{
				LogPilot(World, Skates > 0.f ? TEXT("skates on") : TEXT("skates off"), FString::Printf(TEXT("%.1f,%.0f,%.0f,0"), Skates,
					Dodger->GetActorLocation().X, Dodger->GetActorLocation().Y));
			}
			A.LastSkates = Skates;
			A.bSkatingNow = Skates > 0.f;
			if (Skates <= 0.f)
			{
				A.bHockeyDone = false;
			}
		}

		if (GameMode->IsGameOver() || Dodger->IsDead())
		{
			return; // The celebration plays by itself.
		}

		A.Level = GameMode->GetLevelNumber();
		// The run the plans predict: level 1's plain floor as calibrated, level 2's snow and the skates as they are now.
		{
			const UCharacterMovementComponent* RunMove = Dodger->GetCharacterMovement();
			const bool bFloorRun = A.Level == 2 || Dodger->IsSkating();
			if (bFloorRun && !Dodger->IsPerformingMove() && !RunMove->IsFalling())
			{
				RunSpeed = RunMove->MaxWalkSpeed;
				RunAccel = RunMove->MaxAcceleration;
			}
			else if (!bFloorRun)
			{
				RunSpeed = 750.f;
				RunAccel = 4000.f;
			}
		}
		FState S;
		GatherState(Dodger, S);
		const bool bKicks = Dodger->HasKickBack();
		TArray<FThreat> Threats;
		GatherThreats(Dodger, bKicks, Threats);
		int32 Charging = 0;
		for (const ADodgeLauncher* Launcher : GameMode->GetLaunchers())
		{
			Charging += IsValid(Launcher) && Launcher->IsCharging() ? 1 : 0;
		}

		// A held Thunder Clap goes off once two or more weapons close in together.
		if (GameMode->GetThunderCharges() > 0)
		{
			int32 Close = 0;
			for (const FThreat& Threat : Threats)
			{
				Close += !Threat.bIcicle && FVector::Dist2D(Threat.P, S.Ref) < 420.f ? 1 : 0;
			}
			if (Close >= 2 && GameMode->UseThunderClap())
			{
				LogPilot(World, TEXT("thunder"), FString::Printf(TEXT("%d,0,0,0"), Close));
				const FVector Ref = S.Ref;
				Threats.RemoveAll([&Ref](const FThreat& Threat) { return !Threat.bIcicle && FVector::Dist2D(Threat.P, Ref) < 420.f; });
			}
		}

		// Where to run when nothing needs dodging.
		FVector Steer = FVector::ZeroVector;
		if (Now < A.SteerOverrideUntil)
		{
			Steer = A.SteerOverride;
		}
		else
		{
			const FVector Target = SteerTarget(S, Now);
			const FVector To = (Target - S.Ref) * FVector(1.f, 1.f, 0.f);
			Steer = To.Size() > 70.f ? To.GetSafeNormal() : FVector::ZeroVector;
		}

		const UCharacterMovementComponent* Move = Dodger->GetCharacterMovement();
		bool bHockey = false;
		if (A.bIce && A.bSkatingNow)
		{
			const bool bOnFoot = !A.bActive && !Dodger->IsPerformingMove() && !Move->IsFalling();
			// The skates running out at speed: plant (the stand button) for a hockey stop's spray, once a pair.
			if (!A.bHockeyDone && bOnFoot && GameMode->GetSkatesRemaining() < 1.1f && S.Vel.Size() > 600.f)
			{
				A.bHockeyDone = true;
				A.HockeyUntil = Now + 0.7;
				LogPilot(World, TEXT("hockey"), FString::Printf(TEXT("%.0f,%.0f,%.0f,0"), S.Vel.Size(), S.Ref.X, S.Ref.Y));
			}
			bHockey = Now < A.HockeyUntil;
			if (bHockey)
			{
				Dodger->HoldStandMode();
				Steer = FVector::ZeroVector;
			}
			else if (Now >= A.SteerOverrideUntil && bOnFoot)
			{
				// Between dodges, a slalom round the arena: round a 5.5 m circle with a weave either side of it, so the
				// blades carve hard turns (and spray) instead of running to a point and stopping.
				const FVector Out = S.Ref.Size2D() > 1.f ? S.Ref.GetSafeNormal2D() : FVector::ForwardVector;
				const FVector Round = FVector::CrossProduct(FVector::UpVector, Out);
				const float Radial = FMath::Clamp((550.f - S.Ref.Size2D()) / 250.f, -1.2f, 1.2f);
				const FVector Base = (Round + Out * Radial).GetSafeNormal2D();
				const float Weave = 55.f * FMath::Sin(static_cast<float>(Now) * 2.f * PI / 1.5f);
				Steer = Base.RotateAngleAxis(Weave, FVector::UpVector);
			}
		}
		const bool bFree = !A.bActive && !Dodger->IsPerformingMove() && !Move->IsFalling() && Now >= A.CooldownUntil
			&& A.PendingFlipAt < 0.0 && !bHockey;
		// Kaede: her stance first, for a blade she can cut; while it runs, nothing else is planned.
		if (Dodger->GetHero() == EDodgeHero::Kaede && !Move->IsFalling() && TickKaede(Dodger, Threats, bFree))
		{
			return;
		}
		bool bTrouble = false; // Tsuki: no move works (or the one playing will not): her rewind step, if it is safe.
		if (!bFree && A.Tables.Num() == VarCount && GFrameCounter % 3 == 0)
		{
			FPlan Busy;
			EvaluatePlan(S, Threats, Busy);
			if (Busy.Clearance < 0.f)
			{
				bTrouble = true;
				LogPilot(World, TEXT("busy"), FString::Printf(TEXT("%s,%.1f,%d,%d"), *VarName(A.ActiveVar), Busy.Clearance, A.bActive ? 1 : 0,
					Dodger->IsPerformingMove() ? 1 : 0));
			}
		}
		if (bFree && A.Tables.Num() == VarCount)
		{
			FPlan Continue;
			Continue.RunDir = Steer;
			EvaluatePlan(S, Threats, Continue);
			const bool bNeed = Continue.Clearance < 0.f;
			const bool bStyle = !bNeed && !bKicks && Continue.MainGap < 70.f;
			// Moves for their own sake (decoys, liveliness) only while no ninja is winding up: a long move started just
			// before a throw cannot answer it.
			const bool bQuiet = Charging == 0 && Threats.IsEmpty();
			const bool bClones = bQuiet && GameMode->GetCloneRemaining() > 0.f && Now - A.LastMoveEnd > 0.35;
			const bool bBored = bQuiet && Now - A.LastMoveEnd > 1.4f;
			if (bNeed || bStyle || bClones || bBored)
			{
				TArray<FPlan> Now0;
				BuildCandidates(S, Threats, 0.f, Steer, !bNeed, Now0, Now);
				const FPlan* Best0 = PickBest(S, Threats, Now0, Charging, bNeed);
				bool bWait = false;
				if (bNeed || bStyle)
				{
					// Leave it as late as still works: the later the move, the closer the pass.
					TArray<FPlan> Later;
					BuildCandidates(S, Threats, 3.f * FrameDt, Steer, true, Later, Now);
					const FPlan* BestLater = PickBest(S, Threats, Later, Charging, false);
					bWait = BestLater && (!Best0 || BestLater->Score >= Best0->Score - 0.05f);
				}
				if (bNeed && (bWait || !Best0 || Best0->Clearance < 0.f))
				{
					bTrouble |= !bWait;
					LogPilot(World, bWait ? TEXT("wait") : TEXT("stuck"), FString::Printf(TEXT("%.1f,%s,%.1f,%d"), Continue.Clearance,
						Best0 ? *VarName(Best0->Var) : TEXT("none"), Best0 ? Best0->Clearance : -999.f, Threats.Num()));
				}
				if (!bWait && Best0 && (Best0->Clearance >= 0.f || Best0->Clearance > Continue.Clearance + 5.f))
				{
					StartPlan(Dodger, S, *Best0, bNeed ? TEXT("need") : bStyle ? TEXT("style") : bClones ? TEXT("clone") : TEXT("bored"),
						Continue.Clearance);
					if (Best0->Var < 0)
					{
						Steer = Best0->RunDir;
					}
				}
			}
		}

		if (bTrouble && Dodger->GetHero() == EDodgeHero::Tsuki && TryTsukiRewind(Dodger, Threats))
		{
			// The step ended whatever move was playing: the plan is over.
			A.bActive = false;
			A.LastMoveEnd = Now;
			A.PendingFlipAt = -1.0;
			return;
		}
		if (!Dodger->IsSelfPropelled() && !Move->IsFalling() && !Steer.IsNearlyZero())
		{
			Dodger->AddMovementInput(Steer, 1.f);
		}
	}

	void WriteFrame(ADodgePlayerController* Controller, ADodgeCharacter* Dodger, ADodgeGameMode* GameMode)
	{
		FAutopilot& A = Pilot();
		UWorld* World = Dodger ? Dodger->GetWorld() : nullptr;
		if (!World || !GameMode)
		{
			return;
		}
		const ADodgeVictory* Victory = GameMode->GetVictory();
		const float VictoryAge = IsValid(Victory) && Victory->IsPlaying() ? Victory->GetAge() : -1.f;
		const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper();
		WriteLine(A.FrameLog, FString::Printf(TEXT("%llu,%d,%.4f,%.4f,%.3f,%.3f,%d,%d,%.3f,%d,%d,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.3f,%.0f,%.0f,%.0f"),
			static_cast<unsigned long long>(GFrameCounter), A.bRecording ? A.RecIndex : -1, WorldNow(World),
			UGameplayStatics::GetGlobalTimeDilation(World), Controller->GetDodgeCamBlend(), VictoryAge,
			static_cast<int32>(GameMode->GetPhase()), GameMode->GetWaveIndex(), GameMode->GetSurvivalTime(),
			Score ? Score->GetScore() : 0, Score ? Score->GetMultiplier() : 0, Dodger->GetLives(), static_cast<int32>(Dodger->GetCurrentMove()),
			Dodger->GetCharacterMovement()->IsFalling() ? 1 : 0,
			A.MusicVol[0], A.MusicVol[1], A.MusicVol[2], A.MusicVol[3], A.MusicVol[4], A.MusicVol[5], A.MusicMuffle, A.MusicLowPass,
			Dodger->GetActorLocation().X, Dodger->GetActorLocation().Y));
	}
}

namespace DodgeAutopilot
{
	bool IsEnabled()
	{
		static const bool bOn = FCommandLine::IsInitialized() && FParse::Param(FCommandLine::Get(), TEXT("DodgeAutopilot"));
		return bOn;
	}

	bool IsEndCard()
	{
		static const bool bOn = IsEnabled() && FParse::Param(FCommandLine::Get(), TEXT("DodgeTrailerCard"));
		return bOn;
	}

	bool IsCleanHUD()
	{
		static const bool bOn = IsEnabled() && FParse::Param(FCommandLine::Get(), TEXT("DodgeTrailerCleanHUD"));
		return bOn;
	}

	bool ShowCallouts()
	{
		static const bool bOn = IsCleanHUD() && FParse::Param(FCommandLine::Get(), TEXT("DodgeTrailerCallouts"));
		return bOn;
	}

	bool HideTitle()
	{
		if (!IsEndCard())
		{
			return false;
		}
		const FAutopilot& A = Pilot();
		return A.BeautyFrames > 0 && !A.bAttractStarted;
	}

	bool IsLogoOnly()
	{
		static const bool bOn = IsEndCard() && FParse::Param(FCommandLine::Get(), TEXT("DodgeTrailerLogoOnly"));
		return bOn;
	}

	double RealSeconds()
	{
		return IsEnabled() ? FApp::GetCurrentTime() : FPlatformTime::Seconds();
	}

	void Tick(ADodgePlayerController* Controller, ADodgeCharacter* Dodger, float RealDeltaSeconds)
	{
		if (!IsEnabled() || !Controller)
		{
			return;
		}
		InitPilot();
		FAutopilot& A = Pilot();
		A.Clock += RealDeltaSeconds;
		if (A.QuitIn >= 0.f)
		{
			A.QuitIn -= RealDeltaSeconds;
			if (A.QuitIn < 0.f)
			{
				CloseLogs();
				Controller->ConsoleCommand(TEXT("quit"));
				A.QuitIn = 1000.f;
			}
			return;
		}
		ADodgeGameMode* GameMode = Controller->GetWorld()->GetAuthGameMode<ADodgeGameMode>();
		if (!Dodger || !GameMode)
		{
			return;
		}
		if (A.bCalibrate)
		{
			TickCalibrate(Controller, Dodger);
			return;
		}

		if (A.bCard)
		{
			// The end card: the title's attract screen, the logo dropping in, recorded for a few seconds.
			if (A.Clock >= A.Warmup && !A.bCardStarted)
			{
				A.bCardStarted = true;
				A.bRecording = true;
				A.RecStartFrame = GFrameCounter;
				A.RecordFrames = A.RecordFrames > 0 ? A.RecordFrames : 330 + FMath::Max(A.BeautyFrames, 0);
			}
			// -DodgeTrailerOrbit: the beauty frames' camera circles slowly round him (held by hand, so not the title drift).
			if (A.bOrbit)
			{
				FDodgeCameraStyleInfo Style = UDodgeSettingsSubsystem::GetCameraStyle(EDodgeCameraStyle::Classic);
				Style.FOV = A.Orbit[2];
				Style.AimHeight = A.Orbit[5];
				Style.Lead = 0.f;
				Style.MovePush = 0.f;
				Dodger->ApplyCameraStyle(Style);
				Dodger->SetCameraAngle(A.Orbit[0], A.Orbit[3] + A.Orbit[4] * (A.RecIndex / 60.f));
				Dodger->SetCameraDistance(A.Orbit[1], false);
			}
			// -DodgeTrailerBeauty=N: N frames of the drifting title camera with nothing drawn, then the logo.
			if (A.bCardStarted && !A.bAttractStarted && A.RecIndex >= FMath::Max(A.BeautyFrames, 0))
			{
				A.bAttractStarted = true;
				if (ADodgeHUD* Menus = Cast<ADodgeHUD>(Controller->GetHUD()))
				{
					Menus->ShowcaseAttract(true);
				}
				LogPilot(Controller->GetWorld(), TEXT("attract"), TEXT("0,0,0,0"));
			}
		}
		else
		{
			TickPlay(Controller, Dodger, GameMode);
			// Recording: from the round time asked for, to just after the celebration.
			if (!A.bRecording && !A.bRecordDone && A.RecordAt >= 0.f && A.bRoundStarted && GameMode->GetSurvivalTime() >= A.RecordAt)
			{
				A.bRecording = true;
				A.RecStartFrame = GFrameCounter;
				LogPilot(Controller->GetWorld(), TEXT("record"), TEXT("0,0,0,0"));
			}
			if (GameMode->IsGameOver() && !GameMode->IsVictoryPlaying())
			{
				A.AfterVictory = A.AfterVictory < 0.f ? 0.f : A.AfterVictory + RealDeltaSeconds;
				if (A.AfterVictory > 1.2f && A.QuitIn < 0.f)
				{
					A.bRecording = false;
					A.bRecordDone = true;
					A.QuitIn = 1.f; // Let the last frames finish writing.
				}
			}
		}

		if (A.bRecording)
		{
			const FString File = FString::Printf(TEXT("%s/f_%06d.png"), *A.LogDir, A.RecIndex);
			FScreenshotRequest::RequestScreenshot(File, false, false);
		}
		WriteFrame(Controller, Dodger, GameMode);
		if (A.bRecording)
		{
			++A.RecIndex;
			if (A.RecordFrames > 0 && A.RecIndex >= A.RecordFrames)
			{
				A.bRecording = false;
				A.bRecordDone = true;
				A.QuitIn = 1.f;
			}
		}
		if (GFrameCounter % 120 == 0)
		{
			for (TUniquePtr<FArchive>* Ar : { &A.SoundLog, &A.FrameLog, &A.PilotLog })
			{
				if (*Ar) { (*Ar)->Flush(); }
			}
		}
	}

	void LogSound(const UObject* WorldContext, const USoundBase* Sound, float Volume, float Pitch, const FVector* Location)
	{
		if (!IsEnabled() || !Sound)
		{
			return;
		}
		InitPilot();
		FAutopilot& A = Pilot();
		UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
		FVector Cam = FVector::ZeroVector;
		float CamYaw = 0.f;
		if (const APlayerCameraManager* Camera = World ? UGameplayStatics::GetPlayerCameraManager(World, 0) : nullptr)
		{
			Cam = Camera->GetCameraLocation();
			CamYaw = Camera->GetCameraRotation().Yaw;
		}
		const FVector At = Location ? *Location : FVector::ZeroVector;
		WriteLine(A.SoundLog, FString::Printf(TEXT("%llu,%d,%s,%.4f,%.4f,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.1f,%.4f"),
			static_cast<unsigned long long>(GFrameCounter), A.bRecording ? A.RecIndex : -1, *Sound->GetPathName(), Volume, Pitch,
			Location ? 1 : 0, At.X, At.Y, At.Z, Cam.X, Cam.Y, Cam.Z, CamYaw, World ? UGameplayStatics::GetGlobalTimeDilation(World) : 1.f));
	}

	void LogMusic(const float* Volumes, int32 Count, float Master, float Muffle, float LowPassHz)
	{
		if (!IsEnabled())
		{
			return;
		}
		FAutopilot& A = Pilot();
		for (int32 Index = 0; Index < FMath::Min(Count, 8); ++Index)
		{
			A.MusicVol[Index] = Volumes[Index] * Master;
		}
		A.MusicMuffle = Muffle;
		A.MusicLowPass = LowPassHz;
	}

	void NoteMusicStart(int32 Layer)
	{
		if (!IsEnabled())
		{
			return;
		}
		InitPilot();
		FAutopilot& A = Pilot();
		WriteLine(A.PilotLog, FString::Printf(TEXT("%llu,%d,0,musicstart,%d,0,0,0"), static_cast<unsigned long long>(GFrameCounter),
			A.bRecording ? A.RecIndex : -1, Layer));
	}
}
