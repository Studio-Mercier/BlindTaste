// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "MobileSubpassBloomWeights.h"

#ifdef WITH_OCULUS_BRANCH

namespace OculusXR::FastBloomWeights
{
	namespace
	{
		static constexpr int32 MaxTargetGaussians = 7;
		static constexpr double Pi = 3.14159265358979323846;

		struct FGaussian
		{
			double VarianceX = 0.0;
			double VarianceY = 0.0;
			double Amplitude = 0.0;
		};

		struct FGaussianMixture
		{
			TStaticArray<FGaussian, MaxTargetGaussians> Components{};
			int32 NumComponents = 0;

			void Add(const FVector2d& Variance, double Amplitude)
			{
				if (Variance.X > 0.0 && Variance.Y > 0.0 && Amplitude > 0.0)
				{
					check(NumComponents < MaxTargetGaussians);
					Components[NumComponents++] = { Variance.X, Variance.Y, Amplitude };
				}
			}

			void AddVariance(const FVector2d& Variance)
			{
				for (int32 Component = 0; Component < NumComponents; ++Component)
				{
					Components[Component].VarianceX += Variance.X;
					Components[Component].VarianceY += Variance.Y;
				}
			}
		};

		static bool IsValidExtent(FIntPoint Extent)
		{
			return Extent.X > 0 && Extent.Y > 0;
		}

		static bool IsSupportedKernel(EKernel Kernel)
		{
			return Kernel == EKernel::CanonicalDualFilter || Kernel == EKernel::FastBox;
		}

		static bool IsSupportedTarget(ETarget Target)
		{
			return Target == ETarget::BroadProduction
				|| Target == ETarget::DeferredGaussian
				|| Target == ETarget::StockMobile;
		}

		static FVector2d VarianceInReferencePixels(
			double TapCenterVariance,
			FIntPoint TextureExtent,
			FIntPoint ReferenceExtent)
		{
			const double ScaleX = static_cast<double>(ReferenceExtent.X) / TextureExtent.X;
			const double ScaleY = static_cast<double>(ReferenceExtent.Y) / TextureExtent.Y;
			return FVector2d(
				TapCenterVariance * FMath::Square(ScaleX),
				TapCenterVariance * FMath::Square(ScaleY));
		}

		static double GaussianInnerProduct(const FGaussian& A, const FGaussian& B)
		{
			const double SumVarianceX = A.VarianceX + B.VarianceX;
			const double SumVarianceY = A.VarianceY + B.VarianceY;
			if (SumVarianceX <= 0.0 || SumVarianceY <= 0.0)
			{
				return 0.0;
			}
			return 1.0 / (2.0 * Pi * FMath::Sqrt(SumVarianceX * SumVarianceY));
		}

		static FGaussianMixture BuildDeferredGaussianTarget(const FFitKey& Key)
		{
			static constexpr double BloomSizes[MaxPyramidLevels] = {
				0.3, 1.0, 2.0, 10.0, 30.0, 64.0
			};
			static constexpr double BloomTints[MaxPyramidLevels] = {
				0.3465, 0.138, 0.1176, 0.066, 0.066, 0.061
			};
			static constexpr double BloomSizeScale = 4.0;
			static constexpr double GaussianVarianceDivisor = 33.4;

			FGaussianMixture Target;
			for (int32 Level = 0; Level < MaxPyramidLevels; ++Level)
			{
				const double Radius = static_cast<double>(Key.TargetExtent.X)
					* BloomSizes[Level]
					* BloomSizeScale
					* 0.01
					* 0.5;
				const double Variance = FMath::Square(Radius) / GaussianVarianceDivisor;
				Target.Add(FVector2d(Variance, Variance), BloomTints[Level]);
			}

			// This fixed target models the six deferred Gaussian stages themselves.
			// Their downsample prefilter/reconstruction footprint is intentionally omitted:
			// it is phase-dependent and small relative to the authored Gaussian radii.
			return Target;
		}

		static FGaussianMixture BuildBroadProductionTarget(const FFitKey& Key)
		{
			// These profiles were qualified against UE's default bloom PSF at 1/8 extraction.
			static constexpr double ReferenceFits[MaxPyramidLevels][MaxOctaveWeights] = {
				{ 0.0, 0.028193, 0.0, 0.0, 0.0, 0.0, 0.0 },
				{ 0.0, 0.032705, 0.002166, 0.0, 0.0, 0.0, 0.0 },
				{ 0.0, 0.026206, 0.005365, 0.002746, 0.0, 0.0, 0.0 },
				{ 0.0, 0.025683, 0.0, 0.003391, 0.013508, 0.0, 0.0 },
				{ 0.0, 0.021881, 0.0, 0.003830, 0.006611, 0.009065, 0.0 },
				{ 0.0, 0.019680, 0.0, 0.003300, 0.006940, 0.004210, 0.006800 },
			};
			static constexpr double ReferenceDownsample = 8.0;
			// Compensate for projecting the historical target onto the current corrected
			// basis; 1.10 minimizes normalized analytic L2 across the ship geometries.
			static constexpr double BroadSpreadScale = 1.10;
			static constexpr double VarianceScale = BroadSpreadScale
				* BroadSpreadScale
				* ReferenceDownsample
				* ReferenceDownsample;

			FGaussianMixture Target;
			for (int32 Level = 1; Level <= Key.NumLevels; ++Level)
			{
				const double Amplitude = ReferenceFits[Key.NumLevels - 1][Level];
				// The historical fitter measured down taps in destination-pixel units.
				// Before BroadSpreadScale, its 7/9 variance is 2.8x the current canonical
				// basis (5/18) and 7x the fast-box basis (1/9). Preserve this target because
				// ReferenceFits was fitted against it; ComputeAnalyticFit projects it onto
				// the selected current basis.
				const double PyramidVariance = (7.0 / 9.0)
					* (static_cast<double>(1 << (2 * Level)) - 1.0);
				const double Variance = PyramidVariance * VarianceScale;
				Target.Add(FVector2d(Variance, Variance), Amplitude);
			}
			return Target;
		}

		static double CircleFilterVariance(int32 RingTaps, double Radius)
		{
			// Uniform angular taps have mean cos^2(theta) == 1/2 per axis. The center
			// tap has zero offset, and all taps (ring plus center) have equal weight.
			return (static_cast<double>(RingTaps) / static_cast<double>(RingTaps + 1))
				* 0.5
				* FMath::Square(Radius);
		}

		static FGaussianMixture BuildStockMobileTarget(const FFitKey& Key)
		{
			static constexpr double BloomTints[MaxPyramidLevels] = {
				0.3465, 0.138, 0.1176, 0.066, 0.066, 0.061
			};
			static constexpr double BloomSetupTapCenterVariance = 1.0;
			const double DownFilterVariance = CircleFilterVariance(14, 0.66 * 4.0);
			const double UpFilterVariance = CircleFilterVariance(7, 0.66 * 2.0);
			const double NarrowFilterVariance = CircleFilterVariance(6, 0.66 * 0.5);

			const FIntPoint BloomSetupExtent = FIntPoint::DivideAndRoundUp(
				Key.TargetExtent,
				2);
			TStaticArray<FIntPoint, MaxPyramidLevels> DownExtents{};
			TStaticArray<FVector2d, MaxPyramidLevels> DownVariances{};

			// BloomSetup is nonlinear because of Karis weighting and thresholding. For
			// the post-extraction PSF, approximate its four explicit diagonal tap centers
			// by their unit per-axis variance in reference pixels.
			FVector2d AccumulatedVariance(
				BloomSetupTapCenterVariance,
				BloomSetupTapCenterVariance);
			FIntPoint DownSourceExtent = BloomSetupExtent;
			for (int32 Level = 0; Level < MaxPyramidLevels; ++Level)
			{
				DownExtents[Level] = FIntPoint::DivideAndRoundUp(
					DownSourceExtent,
					2);
				AccumulatedVariance += VarianceInReferencePixels(
					DownFilterVariance,
					DownSourceExtent,
					Key.TargetExtent);
				DownVariances[Level] = AccumulatedVariance;
				DownSourceExtent = DownExtents[Level];
			}

			FGaussianMixture Target;
			Target.Add(
				DownVariances[4]
					+ VarianceInReferencePixels(
						UpFilterVariance,
						DownExtents[4],
						Key.TargetExtent),
				BloomTints[4]);
			Target.Add(
				DownVariances[5]
					+ VarianceInReferencePixels(
						UpFilterVariance,
						DownExtents[5],
						Key.TargetExtent),
				BloomTints[5]);

			FIntPoint CurrentOutputExtent = DownExtents[4];
			for (int32 Level = 3; Level >= 1; --Level)
			{
				Target.AddVariance(VarianceInReferencePixels(
					UpFilterVariance,
					CurrentOutputExtent,
					Key.TargetExtent));
				Target.Add(
					DownVariances[Level]
						+ VarianceInReferencePixels(
							UpFilterVariance,
							DownExtents[Level],
							Key.TargetExtent),
					BloomTints[Level]);
				CurrentOutputExtent = DownExtents[Level];
			}

			Target.AddVariance(VarianceInReferencePixels(
				UpFilterVariance,
				CurrentOutputExtent,
				Key.TargetExtent));
			Target.Add(
				DownVariances[0]
					+ VarianceInReferencePixels(
						UpFilterVariance,
						DownExtents[0],
						Key.TargetExtent),
				BloomTints[1] * 0.5);

			// Stock mobile adds Bloom1 separately in SunMerge. It uses a narrow
			// center-plus-six-ring filter on BloomSetup and half of Bloom1Tint; the
			// common /5 and bloom-intensity factors do not affect the fitted shape.
			Target.Add(
				FVector2d(
					BloomSetupTapCenterVariance,
					BloomSetupTapCenterVariance)
					+ VarianceInReferencePixels(
						NarrowFilterVariance,
						BloomSetupExtent,
						Key.TargetExtent),
				BloomTints[0] * 0.5);
			return Target;
		}

		static FGaussianMixture BuildTarget(const FFitKey& Key)
		{
			switch (Key.Target)
			{
				case ETarget::BroadProduction:
					return BuildBroadProductionTarget(Key);
				case ETarget::DeferredGaussian:
					return BuildDeferredGaussianTarget(Key);
				case ETarget::StockMobile:
					return BuildStockMobileTarget(Key);
			}
			return FGaussianMixture();
		}

		static bool SolveLinearSystem(
			double Matrix[MaxPyramidLevels][MaxPyramidLevels],
			double RightHandSide[MaxPyramidLevels],
			int32 Size,
			double OutSolution[MaxPyramidLevels])
		{
			for (int32 Pivot = 0; Pivot < Size; ++Pivot)
			{
				int32 BestRow = Pivot;
				double BestMagnitude = FMath::Abs(Matrix[Pivot][Pivot]);
				for (int32 Row = Pivot + 1; Row < Size; ++Row)
				{
					const double Magnitude = FMath::Abs(Matrix[Row][Pivot]);
					if (Magnitude > BestMagnitude)
					{
						BestMagnitude = Magnitude;
						BestRow = Row;
					}
				}
				if (BestMagnitude <= 1.0e-20 || !FMath::IsFinite(BestMagnitude))
				{
					return false;
				}
				if (BestRow != Pivot)
				{
					for (int32 Column = Pivot; Column < Size; ++Column)
					{
						Swap(Matrix[Pivot][Column], Matrix[BestRow][Column]);
					}
					Swap(RightHandSide[Pivot], RightHandSide[BestRow]);
				}

				const double PivotValue = Matrix[Pivot][Pivot];
				for (int32 Row = Pivot + 1; Row < Size; ++Row)
				{
					const double Factor = Matrix[Row][Pivot] / PivotValue;
					for (int32 Column = Pivot; Column < Size; ++Column)
					{
						Matrix[Row][Column] -= Factor * Matrix[Pivot][Column];
					}
					RightHandSide[Row] -= Factor * RightHandSide[Pivot];
				}
			}

			for (int32 Row = Size - 1; Row >= 0; --Row)
			{
				double Value = RightHandSide[Row];
				for (int32 Column = Row + 1; Column < Size; ++Column)
				{
					Value -= Matrix[Row][Column] * OutSolution[Column];
				}
				OutSolution[Row] = Value / Matrix[Row][Row];
				if (!FMath::IsFinite(OutSolution[Row]))
				{
					return false;
				}
			}
			return true;
		}

		static bool SolveActiveSetNNLS(
			const double Gram[MaxPyramidLevels][MaxPyramidLevels],
			const double Projection[MaxPyramidLevels],
			int32 Size,
			double OutWeights[MaxPyramidLevels])
		{
			bool bPassive[MaxPyramidLevels] = {};
			for (int32 Index = 0; Index < Size; ++Index)
			{
				OutWeights[Index] = 0.0;
			}

			double ProjectionScale = 0.0;
			for (int32 Index = 0; Index < Size; ++Index)
			{
				ProjectionScale = FMath::Max(
					ProjectionScale,
					FMath::Abs(Projection[Index]));
			}
			const double Tolerance = FMath::Max(1.0e-14, ProjectionScale * 1.0e-10);

			for (int32 OuterIteration = 0;
				OuterIteration < Size * Size * 2;
				++OuterIteration)
			{
				int32 Entering = INDEX_NONE;
				double BestGradient = Tolerance;
				for (int32 Row = 0; Row < Size; ++Row)
				{
					if (bPassive[Row])
					{
						continue;
					}
					double Gradient = Projection[Row];
					for (int32 Column = 0; Column < Size; ++Column)
					{
						Gradient -= Gram[Row][Column] * OutWeights[Column];
					}
					if (Gradient > BestGradient)
					{
						BestGradient = Gradient;
						Entering = Row;
					}
				}
				if (Entering == INDEX_NONE)
				{
					break;
				}
				bPassive[Entering] = true;

				bool bInnerSolved = false;
				for (int32 InnerIteration = 0;
					InnerIteration < Size * Size * 2;
					++InnerIteration)
				{
					int32 ActiveIndices[MaxPyramidLevels] = {};
					int32 ActiveCount = 0;
					for (int32 Index = 0; Index < Size; ++Index)
					{
						if (bPassive[Index])
						{
							ActiveIndices[ActiveCount++] = Index;
						}
					}

					double ActiveMatrix[MaxPyramidLevels][MaxPyramidLevels] = {};
					double ActiveRhs[MaxPyramidLevels] = {};
					double ActiveSolution[MaxPyramidLevels] = {};
					double MaxDiagonal = 0.0;
					for (int32 Row = 0; Row < ActiveCount; ++Row)
					{
						ActiveRhs[Row] = Projection[ActiveIndices[Row]];
						for (int32 Column = 0; Column < ActiveCount; ++Column)
						{
							ActiveMatrix[Row][Column] =
								Gram[ActiveIndices[Row]][ActiveIndices[Column]];
						}
						MaxDiagonal = FMath::Max(
							MaxDiagonal,
							ActiveMatrix[Row][Row]);
					}
					const double Regularization = FMath::Max(
						1.0e-20,
						MaxDiagonal * 1.0e-10);
					for (int32 Diagonal = 0; Diagonal < ActiveCount; ++Diagonal)
					{
						ActiveMatrix[Diagonal][Diagonal] += Regularization;
					}
					if (!SolveLinearSystem(
							ActiveMatrix,
							ActiveRhs,
							ActiveCount,
							ActiveSolution))
					{
						return false;
					}

					double Candidate[MaxPyramidLevels] = {};
					bool bAllPositive = true;
					for (int32 Active = 0; Active < ActiveCount; ++Active)
					{
						Candidate[ActiveIndices[Active]] = ActiveSolution[Active];
						bAllPositive &= ActiveSolution[Active] > Tolerance;
					}
					if (bAllPositive)
					{
						for (int32 Index = 0; Index < Size; ++Index)
						{
							OutWeights[Index] = Candidate[Index];
						}
						bInnerSolved = true;
						break;
					}

					double Alpha = 1.0;
					for (int32 Index = 0; Index < Size; ++Index)
					{
						if (bPassive[Index] && Candidate[Index] <= Tolerance)
						{
							const double Denominator =
								OutWeights[Index] - Candidate[Index];
							if (Denominator > 0.0)
							{
								Alpha = FMath::Min(
									Alpha,
									OutWeights[Index] / Denominator);
							}
						}
					}
					for (int32 Index = 0; Index < Size; ++Index)
					{
						OutWeights[Index] += Alpha * (Candidate[Index] - OutWeights[Index]);
						if (bPassive[Index] && OutWeights[Index] <= Tolerance)
						{
							OutWeights[Index] = 0.0;
							bPassive[Index] = false;
						}
					}
				}
				if (!bInnerSolved)
				{
					return false;
				}
			}

			double WeightSum = 0.0;
			for (int32 Index = 0; Index < Size; ++Index)
			{
				if (!FMath::IsFinite(OutWeights[Index]) || OutWeights[Index] < 0.0)
				{
					return false;
				}
				WeightSum += OutWeights[Index];

				double Gradient = Projection[Index];
				for (int32 Column = 0; Column < Size; ++Column)
				{
					Gradient -= Gram[Index][Column] * OutWeights[Column];
				}
				const double KktTolerance = FMath::Max(
					Tolerance * 100.0,
					ProjectionScale * 1.0e-6);
				if ((OutWeights[Index] > Tolerance
						&& FMath::Abs(Gradient) > KktTolerance)
					|| (OutWeights[Index] <= Tolerance
						&& Gradient > KktTolerance))
				{
					return false;
				}
			}
			return WeightSum > 0.0;
		}

		static bool SolveBestSingleBasis(
			const double Gram[MaxPyramidLevels][MaxPyramidLevels],
			const double Projection[MaxPyramidLevels],
			double TargetNorm,
			int32 Size,
			double OutWeights[MaxPyramidLevels])
		{
			for (int32 Index = 0; Index < Size; ++Index)
			{
				OutWeights[Index] = 0.0;
			}

			int32 BestIndex = INDEX_NONE;
			double BestWeight = 0.0;
			double BestSquaredError = TargetNorm;
			for (int32 Index = 0; Index < Size; ++Index)
			{
				const double BasisNorm = Gram[Index][Index];
				if (BasisNorm <= 0.0 || !FMath::IsFinite(BasisNorm))
				{
					continue;
				}

				const double Weight = FMath::Max(0.0, Projection[Index] / BasisNorm);
				const double SquaredError = FMath::Max(
					0.0,
					TargetNorm - 2.0 * Weight * Projection[Index]
						+ FMath::Square(Weight) * BasisNorm);
				if (Weight > 0.0
					&& FMath::IsFinite(SquaredError)
					&& (BestIndex == INDEX_NONE || SquaredError < BestSquaredError))
				{
					BestIndex = Index;
					BestWeight = Weight;
					BestSquaredError = SquaredError;
				}
			}

			if (BestIndex == INDEX_NONE)
			{
				return false;
			}
			OutWeights[BestIndex] = BestWeight;
			return true;
		}

		static double ComputeTargetNorm(const FGaussianMixture& Target)
		{
			double TargetNorm = 0.0;
			for (int32 A = 0; A < Target.NumComponents; ++A)
			{
				for (int32 B = 0; B < Target.NumComponents; ++B)
				{
					TargetNorm += Target.Components[A].Amplitude
						* Target.Components[B].Amplitude
						* GaussianInnerProduct(
							Target.Components[A],
							Target.Components[B]);
				}
			}
			return TargetNorm;
		}

		static double ComputeRelativeResidual(
			const double Gram[MaxPyramidLevels][MaxPyramidLevels],
			const double Projection[MaxPyramidLevels],
			const double Weights[MaxPyramidLevels],
			double TargetNorm,
			int32 Size)
		{
			double FitNorm = 0.0;
			double FitProjection = 0.0;
			for (int32 Row = 0; Row < Size; ++Row)
			{
				FitProjection += Weights[Row] * Projection[Row];
				for (int32 Column = 0; Column < Size; ++Column)
				{
					FitNorm += Weights[Row]
						* Gram[Row][Column]
						* Weights[Column];
				}
			}

			const double SquaredError = FMath::Max(
				0.0,
				TargetNorm - 2.0 * FitProjection + FitNorm);
			return TargetNorm > 0.0 ? SquaredError / TargetNorm : 1.0;
		}
	} // namespace

	FVector2d ComputeOctaveVariance(
		int32 Level,
		FIntPoint SourceExtent,
		FIntPoint ReferenceExtent,
		EKernel Kernel)
	{
		if (Level <= 0
			|| Level > MaxPyramidLevels
			|| !IsValidExtent(SourceExtent)
			|| !IsValidExtent(ReferenceExtent)
			|| !IsSupportedKernel(Kernel))
		{
			return FVector2d::ZeroVector;
		}

		const double DownTapCenterVariance =
			Kernel == EKernel::CanonicalDualFilter ? 0.5 : 0.0;
		// HalfSrcInv is expressed using the destination size, so the explicit
		// eight-tap up kernel has a 1/3 moment in destination texels per axis.
		static constexpr double UpTapCenterVariance = 1.0 / 3.0;

		FVector2d Variance = FVector2d::ZeroVector;
		FIntPoint CurrentExtent = SourceExtent;
		for (int32 Stage = 0; Stage < Level; ++Stage)
		{
			const FIntPoint LowExtent(
				FMath::Max(1, CurrentExtent.X / 2),
				FMath::Max(1, CurrentExtent.Y / 2));
			Variance += VarianceInReferencePixels(
				DownTapCenterVariance,
				CurrentExtent,
				ReferenceExtent);
			Variance += VarianceInReferencePixels(
				UpTapCenterVariance,
				CurrentExtent,
				ReferenceExtent);
			CurrentExtent = LowExtent;
		}
		return Variance;
	}

	FFitResult ComputeAnalyticFit(const FFitKey& Key)
	{
		FFitResult Result;
		if (Key.NumLevels < 1
			|| Key.NumLevels > MaxPyramidLevels
			|| !IsValidExtent(Key.SourceExtent)
			|| !IsValidExtent(Key.ReferenceExtent)
			|| !IsValidExtent(Key.TargetExtent)
			|| !IsSupportedKernel(Key.Kernel)
			|| !IsSupportedTarget(Key.Target))
		{
			return Result;
		}

		const FGaussianMixture Target = BuildTarget(Key);
		if (Target.NumComponents <= 0)
		{
			return Result;
		}

		TStaticArray<FGaussian, MaxPyramidLevels> Basis{};
		for (int32 Index = 0; Index < Key.NumLevels; ++Index)
		{
			const FVector2d Variance = ComputeOctaveVariance(
				Index + 1,
				Key.SourceExtent,
				Key.ReferenceExtent,
				Key.Kernel);
			if (Variance.X <= 0.0 || Variance.Y <= 0.0)
			{
				return Result;
			}
			Basis[Index] = { Variance.X, Variance.Y, 1.0 };
		}

		double Gram[MaxPyramidLevels][MaxPyramidLevels] = {};
		double Projection[MaxPyramidLevels] = {};
		for (int32 Row = 0; Row < Key.NumLevels; ++Row)
		{
			for (int32 Column = 0; Column < Key.NumLevels; ++Column)
			{
				Gram[Row][Column] = GaussianInnerProduct(
					Basis[Row],
					Basis[Column]);
			}
			for (int32 Component = 0; Component < Target.NumComponents; ++Component)
			{
				Projection[Row] += Target.Components[Component].Amplitude
					* GaussianInnerProduct(Basis[Row], Target.Components[Component]);
			}
		}

		const double TargetNorm = ComputeTargetNorm(Target);
		if (TargetNorm <= 0.0 || !FMath::IsFinite(TargetNorm))
		{
			return Result;
		}

		double SolvedWeights[MaxPyramidLevels] = {};
		bool bSolved = SolveActiveSetNNLS(
			Gram,
			Projection,
			Key.NumLevels,
			SolvedWeights);
		double RelativeResidual = bSolved
			? ComputeRelativeResidual(
				  Gram,
				  Projection,
				  SolvedWeights,
				  TargetNorm,
				  Key.NumLevels)
			: 1.0;
		if (!bSolved || !FMath::IsFinite(RelativeResidual))
		{
			bSolved = SolveBestSingleBasis(
				Gram,
				Projection,
				TargetNorm,
				Key.NumLevels,
				SolvedWeights);
			RelativeResidual = bSolved
				? ComputeRelativeResidual(
					  Gram,
					  Projection,
					  SolvedWeights,
					  TargetNorm,
					  Key.NumLevels)
				: 1.0;
		}
		if (!bSolved
			|| !FMath::IsFinite(RelativeResidual)
			|| RelativeResidual >= static_cast<double>(MaxRelativeResidual))
		{
			return Result;
		}

		for (int32 Index = 0; Index < Key.NumLevels; ++Index)
		{
			Result.Weights[Index + 1] = static_cast<float>(SolvedWeights[Index]);
		}
		Result.RelativeResidual = static_cast<float>(RelativeResidual);
		Result.bValid = true;
		return Result;
	}
} // namespace OculusXR::FastBloomWeights

#endif // WITH_OCULUS_BRANCH
