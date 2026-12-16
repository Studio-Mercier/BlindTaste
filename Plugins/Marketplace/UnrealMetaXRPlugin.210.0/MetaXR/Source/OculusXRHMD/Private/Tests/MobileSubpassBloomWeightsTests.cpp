// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "MobileSubpassBloomWeights.h"

#if defined(WITH_OCULUS_BRANCH) && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

namespace OculusXR::FastBloomWeights
{
	namespace
	{
		static constexpr int32 MaxExpectedTargetGaussians = MaxPyramidLevels + 1;
		static constexpr double TestPi = 3.14159265358979323846;

		struct FExpectedGaussian
		{
			FVector2d Variance = FVector2d::ZeroVector;
			double Amplitude = 0.0;
		};

		struct FExpectedMixture
		{
			TStaticArray<FExpectedGaussian, MaxExpectedTargetGaussians> Components{};
			int32 NumComponents = 0;

			void Add(const FVector2d& Variance, double Amplitude)
			{
				check(NumComponents < MaxExpectedTargetGaussians);
				Components[NumComponents++] = { Variance, Amplitude };
			}

			void AddVariance(const FVector2d& Variance)
			{
				for (int32 Component = 0; Component < NumComponents; ++Component)
				{
					Components[Component].Variance += Variance;
				}
			}
		};

		struct FExpectedSingleBasisFit
		{
			double Weight = 0.0;
			double RelativeResidual = 1.0;
		};

		static FVector2d ScaleVariance(
			double TapCenterVariance,
			FIntPoint TextureExtent,
			FIntPoint ReferenceExtent)
		{
			return FVector2d(
				TapCenterVariance * FMath::Square(static_cast<double>(ReferenceExtent.X) / TextureExtent.X),
				TapCenterVariance * FMath::Square(static_cast<double>(ReferenceExtent.Y) / TextureExtent.Y));
		}

		static double CircleVariance(int32 RingTaps, double Radius)
		{
			return (static_cast<double>(RingTaps) / static_cast<double>(RingTaps + 1))
				* 0.5
				* FMath::Square(Radius);
		}

		static double GaussianInnerProduct(
			const FVector2d& A,
			const FVector2d& B)
		{
			return 1.0 / (2.0 * TestPi * FMath::Sqrt((A.X + B.X) * (A.Y + B.Y)));
		}

		static FExpectedSingleBasisFit ProjectSingleBasis(
			const FExpectedMixture& Target,
			const FVector2d& BasisVariance)
		{
			const double BasisNorm = GaussianInnerProduct(
				BasisVariance,
				BasisVariance);
			double Projection = 0.0;
			double TargetNorm = 0.0;
			for (int32 A = 0; A < Target.NumComponents; ++A)
			{
				Projection += Target.Components[A].Amplitude
					* GaussianInnerProduct(BasisVariance, Target.Components[A].Variance);
				for (int32 B = 0; B < Target.NumComponents; ++B)
				{
					TargetNorm += Target.Components[A].Amplitude
						* Target.Components[B].Amplitude
						* GaussianInnerProduct(
							Target.Components[A].Variance,
							Target.Components[B].Variance);
				}
			}

			const double Weight = Projection / BasisNorm;
			const double SquaredError = FMath::Max(
				0.0,
				TargetNorm - 2.0 * Weight * Projection
					+ FMath::Square(Weight) * BasisNorm);
			return { Weight, SquaredError / TargetNorm };
		}

		static FExpectedMixture BuildExpectedBroadTarget(int32 NumLevels)
		{
			static constexpr double ReferenceFits[MaxPyramidLevels][MaxOctaveWeights] = {
				{ 0.0, 0.028193, 0.0, 0.0, 0.0, 0.0, 0.0 },
				{ 0.0, 0.032705, 0.002166, 0.0, 0.0, 0.0, 0.0 },
				{ 0.0, 0.026206, 0.005365, 0.002746, 0.0, 0.0, 0.0 },
				{ 0.0, 0.025683, 0.0, 0.003391, 0.013508, 0.0, 0.0 },
				{ 0.0, 0.021881, 0.0, 0.003830, 0.006611, 0.009065, 0.0 },
				{ 0.0, 0.019680, 0.0, 0.003300, 0.006940, 0.004210, 0.006800 },
			};

			FExpectedMixture Target;
			for (int32 Level = 1; Level <= NumLevels; ++Level)
			{
				const double Variance = (7.0 / 9.0)
					* (static_cast<double>(1 << (2 * Level)) - 1.0)
					* 64.0
					* 1.10
					* 1.10;
				const double Amplitude = ReferenceFits[NumLevels - 1][Level];
				if (Amplitude > 0.0)
				{
					Target.Add(FVector2d(Variance, Variance), Amplitude);
				}
			}
			return Target;
		}

		static FExpectedMixture BuildExpectedDeferredTarget(FIntPoint ReferenceExtent)
		{
			static constexpr double BloomSizes[MaxPyramidLevels] = {
				0.3, 1.0, 2.0, 10.0, 30.0, 64.0
			};
			static constexpr double BloomTints[MaxPyramidLevels] = {
				0.3465, 0.138, 0.1176, 0.066, 0.066, 0.061
			};

			FExpectedMixture Target;
			for (int32 Level = 0; Level < MaxPyramidLevels; ++Level)
			{
				const double Radius = static_cast<double>(ReferenceExtent.X)
					* BloomSizes[Level]
					* 4.0
					* 0.01
					* 0.5;
				const double Variance = FMath::Square(Radius) / 33.4;
				Target.Add(FVector2d(Variance, Variance), BloomTints[Level]);
			}
			return Target;
		}

		static FExpectedMixture BuildExpectedStockMobileTarget(
			FIntPoint ReferenceExtent)
		{
			static constexpr double BloomTints[MaxPyramidLevels] = {
				0.3465, 0.138, 0.1176, 0.066, 0.066, 0.061
			};
			const double DownVariance = CircleVariance(14, 0.66 * 4.0);
			const double UpVariance = CircleVariance(7, 0.66 * 2.0);
			const double NarrowVariance = CircleVariance(6, 0.66 * 0.5);

			const FIntPoint BloomSetupExtent = FIntPoint::DivideAndRoundUp(
				ReferenceExtent,
				2);
			TStaticArray<FIntPoint, MaxPyramidLevels> DownExtents{};
			TStaticArray<FVector2d, MaxPyramidLevels> DownVariances{};
			FVector2d AccumulatedVariance(1.0, 1.0);
			FIntPoint DownSourceExtent = BloomSetupExtent;
			for (int32 Level = 0; Level < MaxPyramidLevels; ++Level)
			{
				DownExtents[Level] = FIntPoint::DivideAndRoundUp(
					DownSourceExtent,
					2);
				AccumulatedVariance += ScaleVariance(
					DownVariance,
					DownSourceExtent,
					ReferenceExtent);
				DownVariances[Level] = AccumulatedVariance;
				DownSourceExtent = DownExtents[Level];
			}

			FExpectedMixture Target;
			Target.Add(
				DownVariances[4]
					+ ScaleVariance(UpVariance, DownExtents[4], ReferenceExtent),
				BloomTints[4]);
			Target.Add(
				DownVariances[5]
					+ ScaleVariance(UpVariance, DownExtents[5], ReferenceExtent),
				BloomTints[5]);
			FIntPoint CurrentOutputExtent = DownExtents[4];
			for (int32 Level = 3; Level >= 1; --Level)
			{
				Target.AddVariance(ScaleVariance(
					UpVariance,
					CurrentOutputExtent,
					ReferenceExtent));
				Target.Add(
					DownVariances[Level]
						+ ScaleVariance(UpVariance, DownExtents[Level], ReferenceExtent),
					BloomTints[Level]);
				CurrentOutputExtent = DownExtents[Level];
			}
			Target.AddVariance(ScaleVariance(
				UpVariance,
				CurrentOutputExtent,
				ReferenceExtent));
			Target.Add(
				DownVariances[0]
					+ ScaleVariance(UpVariance, DownExtents[0], ReferenceExtent),
				BloomTints[1] * 0.5);
			Target.Add(
				FVector2d(1.0, 1.0)
					+ ScaleVariance(NarrowVariance, BloomSetupExtent, ReferenceExtent),
				BloomTints[0] * 0.5);
			return Target;
		}

		static bool FitsDiffer(
			const FFitResult& A,
			const FFitResult& B,
			int32 NumLevels)
		{
			for (int32 Level = 1; Level <= NumLevels; ++Level)
			{
				if (!FMath::IsNearlyEqual(A.Weights[Level], B.Weights[Level]))
				{
					return true;
				}
			}
			return false;
		}

		static double FitSecondMoment(const FFitResult& Fit, const FFitKey& Key)
		{
			double WeightedVariance = 0.0;
			double WeightSum = 0.0;
			for (int32 Level = 1; Level <= Key.NumLevels; ++Level)
			{
				const double Weight = Fit.Weights[Level];
				const FVector2d Variance = ComputeOctaveVariance(
					Level,
					Key.SourceExtent,
					Key.ReferenceExtent,
					Key.Kernel);
				WeightedVariance += Weight * 0.5 * (Variance.X + Variance.Y);
				WeightSum += Weight;
			}
			return WeightSum > 0.0 ? WeightedVariance / WeightSum : 0.0;
		}
	} // namespace

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FFastBloomOctaveVarianceTest,
		"OculusXR.FastBloom.AnalyticWeights.OctaveVariance",
		EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	bool FFastBloomOctaveVarianceTest::RunTest(const FString& Parameters)
	{
		const FIntPoint IdealExtent(256, 256);
		const FVector2d LevelZero = ComputeOctaveVariance(
			0,
			IdealExtent,
			IdealExtent,
			EKernel::CanonicalDualFilter);
		TestTrue(
			TEXT("Level zero remains sharp and disabled"),
			LevelZero == FVector2d::ZeroVector);

		const FVector2d CanonicalLevelOne = ComputeOctaveVariance(
			1,
			IdealExtent,
			IdealExtent,
			EKernel::CanonicalDualFilter);
		TestTrue(
			TEXT("Canonical level one combines down 1/2 and destination-space up 1/3"),
			FMath::IsNearlyEqual(CanonicalLevelOne.X, 5.0 / 6.0, 1.0e-12)
				&& FMath::IsNearlyEqual(CanonicalLevelOne.Y, 5.0 / 6.0, 1.0e-12));

		const FVector2d CanonicalLevelThree = ComputeOctaveVariance(
			3,
			IdealExtent,
			IdealExtent,
			EKernel::CanonicalDualFilter);
		TestTrue(
			TEXT("Ideal canonical geometry matches the geometric-series moment"),
			FMath::IsNearlyEqual(CanonicalLevelThree.X, 17.5, 1.0e-12)
				&& FMath::IsNearlyEqual(CanonicalLevelThree.Y, 17.5, 1.0e-12));

		const FVector2d FastLevelThree = ComputeOctaveVariance(
			3,
			IdealExtent,
			IdealExtent,
			EKernel::FastBox);
		TestTrue(
			TEXT("Fast downsampling contributes zero explicit tap-center moment"),
			FMath::IsNearlyEqual(FastLevelThree.X, 7.0, 1.0e-12)
				&& FMath::IsNearlyEqual(FastLevelThree.Y, 7.0, 1.0e-12));
		TestTrue(
			TEXT("Canonical and fast kernels have distinct basis moments"),
			CanonicalLevelThree.X > FastLevelThree.X);

		const FIntPoint OddSource(101, 75);
		const FIntPoint OddReference(809, 601);
		const FVector2d OddVariance = ComputeOctaveVariance(
			2,
			OddSource,
			OddReference,
			EKernel::CanonicalDualFilter);
		const double ExpectedX = 0.5 * FMath::Square(809.0 / 101.0)
			+ (1.0 / 3.0) * FMath::Square(809.0 / 101.0)
			+ 0.5 * FMath::Square(809.0 / 50.0)
			+ (1.0 / 3.0) * FMath::Square(809.0 / 50.0);
		const double ExpectedY = 0.5 * FMath::Square(601.0 / 75.0)
			+ (1.0 / 3.0) * FMath::Square(601.0 / 75.0)
			+ 0.5 * FMath::Square(601.0 / 37.0)
			+ (1.0 / 3.0) * FMath::Square(601.0 / 37.0);
		TestTrue(
			TEXT("Odd extents floor-halve independently on each axis"),
			FMath::IsNearlyEqual(OddVariance.X, ExpectedX, 1.0e-9)
				&& FMath::IsNearlyEqual(OddVariance.Y, ExpectedY, 1.0e-9)
				&& !FMath::IsNearlyEqual(OddVariance.X, OddVariance.Y));

		const FVector2d Invalid = ComputeOctaveVariance(
			1,
			FIntPoint::ZeroValue,
			OddReference,
			EKernel::CanonicalDualFilter);
		TestTrue(TEXT("Invalid variance geometry is rejected"), Invalid == FVector2d::ZeroVector);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FFastBloomFixedTargetsTest,
		"OculusXR.FastBloom.AnalyticWeights.FixedTargets",
		EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	bool FFastBloomFixedTargetsTest::RunTest(const FString& Parameters)
	{
		const FIntPoint SourceExtent(211, 219);
		const FIntPoint ReferenceExtent(1681, 1759);
		const FVector2d BasisVariance = ComputeOctaveVariance(
			1,
			SourceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter);

		const FIntPoint EightToOneSource(200, 200);
		const FIntPoint EightToOneReference(1600, 1600);
		const FVector2d CorrectedCanonicalVariance = ComputeOctaveVariance(
			1,
			EightToOneSource,
			EightToOneReference,
			EKernel::CanonicalDualFilter);
		const FVector2d CorrectedFastBoxVariance = ComputeOctaveVariance(
			1,
			EightToOneSource,
			EightToOneReference,
			EKernel::FastBox);
		const double HistoricalEightToOneVariance = (7.0 / 9.0)
			* (4.0 - 1.0)
			* FMath::Square(8.0);
		TestTrue(
			TEXT("Historical target variance deliberately differs from both corrected bases"),
			FMath::IsNearlyEqual(
				HistoricalEightToOneVariance / CorrectedCanonicalVariance.X,
				2.8,
				1.0e-12)
				&& FMath::IsNearlyEqual(
					HistoricalEightToOneVariance / CorrectedFastBoxVariance.X,
					7.0,
					1.0e-12));

		const FExpectedSingleBasisFit BroadExpected = ProjectSingleBasis(
			BuildExpectedBroadTarget(1),
			BasisVariance);
		const FFitResult Broad = ComputeAnalyticFit(FFitKey{
			1,
			SourceExtent,
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::BroadProduction });
		TestTrue(TEXT("Historical broad production target fits"), Broad.bValid);
		TestTrue(
			TEXT("Broad target reconstructs the qualified 1/8 Gaussian mixture"),
			FMath::IsNearlyEqual(
				Broad.Weights[1],
				static_cast<float>(BroadExpected.Weight),
				1.0e-5f)
				&& FMath::IsNearlyEqual(
					Broad.RelativeResidual,
					static_cast<float>(BroadExpected.RelativeResidual),
					1.0e-5f));

		const FExpectedSingleBasisFit DeferredExpected = ProjectSingleBasis(
			BuildExpectedDeferredTarget(ReferenceExtent),
			BasisVariance);
		const FFitResult Deferred = ComputeAnalyticFit(FFitKey{
			1,
			SourceExtent,
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian });
		TestTrue(TEXT("Fixed six-stage deferred target fits"), Deferred.bValid);
		TestTrue(
			TEXT("Deferred target uses the six default sizes, tints, and radius conversion"),
			FMath::IsNearlyEqual(
				Deferred.Weights[1],
				static_cast<float>(DeferredExpected.Weight),
				1.0e-5f)
				&& FMath::IsNearlyEqual(
					Deferred.RelativeResidual,
					static_cast<float>(DeferredExpected.RelativeResidual),
					1.0e-5f));

		const FIntPoint BloomSetupExtent = FIntPoint::DivideAndRoundUp(
			ReferenceExtent,
			2);
		const FIntPoint Down0Extent = FIntPoint::DivideAndRoundUp(
			BloomSetupExtent,
			2);
		TestEqual(
			TEXT("Odd reference geometry keeps BloomSetup at ceil(reference/2)"),
			BloomSetupExtent,
			FIntPoint(841, 880));
		TestEqual(
			TEXT("Down0 is the first down-pass output at ceil(BloomSetup/2)"),
			Down0Extent,
			FIntPoint(421, 440));

		const FExpectedMixture MobileTarget = BuildExpectedStockMobileTarget(
			ReferenceExtent);
		TestEqual(
			TEXT("Stock-mobile fixture contains six broad branches and narrow Bloom1"),
			MobileTarget.NumComponents,
			7);
		const FExpectedSingleBasisFit MobileExpected = ProjectSingleBasis(
			MobileTarget,
			BasisVariance);
		const FFitResult Mobile = ComputeAnalyticFit(FFitKey{
			1,
			SourceExtent,
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::StockMobile });
		TestTrue(TEXT("Fixed Q3+ six-level stock-mobile target fits"), Mobile.bValid);
		TestTrue(
			TEXT("Stock-mobile target uses six ceil-down passes, final up, and narrow Bloom1"),
			FMath::IsNearlyEqual(
				Mobile.Weights[1],
				static_cast<float>(MobileExpected.Weight),
				1.0e-5f)
				&& FMath::IsNearlyEqual(
					Mobile.RelativeResidual,
					static_cast<float>(MobileExpected.RelativeResidual),
					1.0e-5f));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FFastBloomAnalyticFitTest,
		"OculusXR.FastBloom.AnalyticWeights.Fit",
		EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	bool FFastBloomAnalyticFitTest::RunTest(const FString& Parameters)
	{
		const FIntPoint ReferenceExtent(1680, 1760);
		for (const int32 Downsample : { 1, 2, 3, 6, 8, 13, 32 })
		{
			const FIntPoint SourceExtent(
				FMath::Max(1, ReferenceExtent.X / Downsample),
				FMath::Max(1, ReferenceExtent.Y / Downsample));
			for (int32 Depth = 1; Depth <= MaxPyramidLevels; ++Depth)
			{
				for (const EKernel Kernel : {
						 EKernel::CanonicalDualFilter,
						 EKernel::FastBox })
				{
					for (const ETarget Target : {
							 ETarget::BroadProduction,
							 ETarget::DeferredGaussian,
							 ETarget::StockMobile })
					{
						const FFitResult Fit = ComputeAnalyticFit(FFitKey{
							Depth,
							SourceExtent,
							ReferenceExtent,
							ReferenceExtent,
							Kernel,
							Target });
						const bool bInsufficientBroadSupport = Target == ETarget::BroadProduction
							&& Depth == 1
							&& Downsample == 1;
						if (bInsufficientBroadSupport)
						{
							TestFalse(
								TEXT("A single full-resolution octave cannot reproduce the broad production target"),
								Fit.bValid);
							continue;
						}
						TestTrue(TEXT("Supported analytic fit succeeds"), Fit.bValid);
						TestTrue(
							TEXT("Sharp extraction level remains disabled"),
							Fit.Weights[0] == 0.0f);
						TestTrue(
							TEXT("Fit residual is finite and clears the useful-fit threshold"),
							FMath::IsFinite(Fit.RelativeResidual)
								&& Fit.RelativeResidual >= 0.0f
								&& Fit.RelativeResidual < MaxRelativeResidual);

						float Sum = 0.0f;
						for (int32 Level = 1; Level <= MaxPyramidLevels; ++Level)
						{
							TestTrue(
								TEXT("Every fitted weight is finite"),
								FMath::IsFinite(Fit.Weights[Level]));
							TestTrue(
								TEXT("Every fitted weight is nonnegative"),
								Fit.Weights[Level] >= 0.0f);
							if (Level <= Depth)
							{
								Sum += Fit.Weights[Level];
							}
							else
							{
								TestTrue(
									TEXT("Inactive levels remain zero"),
									Fit.Weights[Level] == 0.0f);
							}
						}
						TestTrue(TEXT("Fit retains positive bloom energy"), Sum > 0.0f);
					}
				}
			}
		}

		const FFitKey MultiBasisKey{
			6,
			ReferenceExtent,
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian
		};
		const FFitResult MultiBasisFit = ComputeAnalyticFit(MultiBasisKey);
		TestTrue(TEXT("Representative multi-basis fit succeeds"), MultiBasisFit.bValid);
		const FExpectedMixture DeferredTarget = BuildExpectedDeferredTarget(
			ReferenceExtent);
		double BestSingleResidual = 1.0;
		int32 PositiveWeightCount = 0;
		for (int32 Level = 1; Level <= MultiBasisKey.NumLevels; ++Level)
		{
			const FVector2d BasisVariance = ComputeOctaveVariance(
				Level,
				MultiBasisKey.SourceExtent,
				MultiBasisKey.ReferenceExtent,
				MultiBasisKey.Kernel);
			BestSingleResidual = FMath::Min(
				BestSingleResidual,
				ProjectSingleBasis(DeferredTarget, BasisVariance).RelativeResidual);
			PositiveWeightCount += MultiBasisFit.Weights[Level] > 0.0f ? 1 : 0;
		}
		TestTrue(
			TEXT("Active-set NNLS uses multiple basis functions"),
			PositiveWeightCount > 1);
		TestTrue(
			TEXT("Active-set NNLS beats the target-aware best-single fallback"),
			MultiBasisFit.RelativeResidual + 1.0e-4 < BestSingleResidual);

		const FFitKey DeferredKey{
			4,
			FIntPoint(280, 293),
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian
		};
		const FFitResult First = ComputeAnalyticFit(DeferredKey);
		const FFitResult Second = ComputeAnalyticFit(DeferredKey);
		TestTrue(
			TEXT("Fit residual is deterministic"),
			First.RelativeResidual == Second.RelativeResidual);
		for (int32 Level = 0; Level <= DeferredKey.NumLevels; ++Level)
		{
			TestTrue(
				TEXT("Fit weights are deterministic"),
				First.Weights[Level] == Second.Weights[Level]);
		}

		FFitKey BroadKey = DeferredKey;
		BroadKey.Target = ETarget::BroadProduction;
		const FFitResult Broad = ComputeAnalyticFit(BroadKey);
		TestTrue(TEXT("Representative broad production fit succeeds"), Broad.bValid);
		TestTrue(
			TEXT("Broad production and deferred targets produce distinct fits"),
			FitsDiffer(Broad, First, DeferredKey.NumLevels));
		TestTrue(
			TEXT("Broad production fit has a larger second moment than deferred"),
			FitSecondMoment(Broad, BroadKey) > FitSecondMoment(First, DeferredKey));
		TestFalse(
			TEXT("Target participates in fit-key equality"),
			BroadKey == DeferredKey);

		FFitKey MobileKey = DeferredKey;
		MobileKey.Target = ETarget::StockMobile;
		const FFitResult Mobile = ComputeAnalyticFit(MobileKey);
		TestTrue(
			TEXT("Deferred and stock-mobile targets produce distinct fits"),
			FitsDiffer(First, Mobile, DeferredKey.NumLevels));

		FFitKey FastKey = DeferredKey;
		FastKey.Kernel = EKernel::FastBox;
		const FFitResult Fast = ComputeAnalyticFit(FastKey);
		TestTrue(
			TEXT("Canonical and fast kernels produce distinct fits"),
			FitsDiffer(First, Fast, DeferredKey.NumLevels));

		FFitKey OddGeometryKey = DeferredKey;
		OddGeometryKey.SourceExtent = FIntPoint(279, 291);
		const FFitResult OddGeometry = ComputeAnalyticFit(OddGeometryKey);
		TestTrue(
			TEXT("Exact source geometry changes the fitted profile"),
			FitsDiffer(First, OddGeometry, DeferredKey.NumLevels));
		TestFalse(
			TEXT("Source extent participates in fit-key equality"),
			DeferredKey == OddGeometryKey);

		FFitKey DynamicMobileKey = MobileKey;
		DynamicMobileKey.TargetExtent = FIntPoint(1600, 1680);
		const FFitResult DynamicMobile = ComputeAnalyticFit(DynamicMobileKey);
		TestTrue(
			TEXT("Visible target extent changes the stock-mobile comparison without changing allocation geometry"),
			FitsDiffer(Mobile, DynamicMobile, MobileKey.NumLevels));
		TestFalse(
			TEXT("Target extent participates in fit-key equality"),
			MobileKey == DynamicMobileKey);
		TestFalse(
			TEXT("Kernel participates in fit-key equality"),
			DeferredKey == FastKey);

		const FFitResult EightToOne = ComputeAnalyticFit(FFitKey{
			6,
			FIntPoint(210, 220),
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian });
		TestTrue(TEXT("Exact 8:1 geometry remains solvable"), EightToOne.bValid);
		TestTrue(
			TEXT("Exact 8:1 geometry has no zero-residual special case"),
			EightToOne.RelativeResidual > 0.0f);
		const FFitResult BroadEightToOne = ComputeAnalyticFit(FFitKey{
			6,
			FIntPoint(210, 220),
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::BroadProduction });
		TestTrue(TEXT("Exact 8:1 broad geometry remains solvable"), BroadEightToOne.bValid);
		TestTrue(
			TEXT("Broad target is solver-derived rather than a table shortcut"),
			BroadEightToOne.RelativeResidual > 0.0f);

		const FFitResult TooCoarse = ComputeAnalyticFit(FFitKey{
			6,
			FIntPoint(26, 27),
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian });
		TestFalse(
			TEXT("A nearly zero-improvement 64:1 fit is rejected"),
			TooCoarse.bValid);

		const FFitKey ValidKey{
			4,
			FIntPoint(280, 293),
			ReferenceExtent,
			ReferenceExtent,
			EKernel::CanonicalDualFilter,
			ETarget::DeferredGaussian
		};
		FFitKey InvalidKey = ValidKey;
		InvalidKey.NumLevels = 0;
		TestFalse(TEXT("Zero levels are rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.NumLevels = MaxPyramidLevels + 1;
		TestFalse(TEXT("Excess levels are rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.SourceExtent = FIntPoint::ZeroValue;
		TestFalse(TEXT("Invalid source extent is rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.ReferenceExtent = FIntPoint(-1, 1760);
		TestFalse(TEXT("Invalid reference extent is rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.TargetExtent = FIntPoint(1680, 0);
		TestFalse(TEXT("Invalid target extent is rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.Kernel = static_cast<EKernel>(255);
		TestFalse(TEXT("Unknown kernel is rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		InvalidKey = ValidKey;
		InvalidKey.Target = static_cast<ETarget>(255);
		TestFalse(TEXT("Unknown target is rejected"), ComputeAnalyticFit(InvalidKey).bValid);
		return true;
	}
} // namespace OculusXR::FastBloomWeights

#endif // defined(WITH_OCULUS_BRANCH) && WITH_DEV_AUTOMATION_TESTS
