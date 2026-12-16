// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#include "OculusXRPokeAHoleMesh.h"

#include "Engine/Texture.h"
#include "TextureResource.h"

#if OCULUS_HMD_SUPPORTED_PLATFORMS

namespace OculusXRHMD
{
	static void AppendFaceIndices(const int v0, const int v1, const int v2, const int v3, TArray<int32>& Triangles, bool inverse)
	{
		if (inverse)
		{
			Triangles.Add(v0);
			Triangles.Add(v2);
			Triangles.Add(v1);
			Triangles.Add(v0);
			Triangles.Add(v3);
			Triangles.Add(v2);
		}
		else
		{
			Triangles.Add(v0);
			Triangles.Add(v1);
			Triangles.Add(v2);
			Triangles.Add(v0);
			Triangles.Add(v2);
			Triangles.Add(v3);
		}
	}

#if !UE_VERSION_OLDER_THAN(5, 6, 0)
	static FTextureRHIRef GetTextureRHI(TWeakObjectPtr<UTexture> Texture)
	{
		FTextureResource* TextureResource = Texture.IsValid() ? Texture->GetResource() : nullptr;
		if (TextureResource != nullptr)
		{
			return TextureResource->GetTextureRHI();
		}
		return nullptr;
	};
#endif

	void BuildPokeAHoleMesh(const IStereoLayers::FLayerDesc& LayerDesc, TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector2D>& UV0)
	{
		if (LayerDesc.HasShape<FQuadLayer>())
		{
			const float QuadScale = 0.99f;

#if UE_VERSION_OLDER_THAN(5, 6, 0)
			FIntPoint TexSize = LayerDesc.Texture.IsValid() ? LayerDesc.Texture->GetTexture2D()->GetSizeXY() : LayerDesc.LayerSize;
#else
			FTextureRHIRef TextureRHI = GetTextureRHI(LayerDesc.TextureObj);
			FIntPoint TexSize = TextureRHI.IsValid() && TextureRHI->GetDesc().Dimension == ETextureDimension::Texture2D ? TextureRHI->GetSizeXY() : LayerDesc.LayerSize;
#endif

			float AspectRatio = TexSize.X ? (float)TexSize.Y / (float)TexSize.X : 3.0f / 4.0f;

			float QuadSizeX = LayerDesc.QuadSize.X;
			float QuadSizeY = (LayerDesc.Flags & IStereoLayers::LAYER_FLAG_QUAD_PRESERVE_TEX_RATIO) ? LayerDesc.QuadSize.X * AspectRatio : LayerDesc.QuadSize.Y;

			Vertices.Init(FVector::ZeroVector, 4);
			Vertices[0] = FVector(0.0, -QuadSizeX / 2, -QuadSizeY / 2) * QuadScale;
			Vertices[1] = FVector(0.0, QuadSizeX / 2, -QuadSizeY / 2) * QuadScale;
			Vertices[2] = FVector(0.0, QuadSizeX / 2, QuadSizeY / 2) * QuadScale;
			Vertices[3] = FVector(0.0, -QuadSizeX / 2, QuadSizeY / 2) * QuadScale;

			UV0.Init(FVector2D::ZeroVector, 4);
			UV0[0] = FVector2D(0, 1);
			UV0[1] = FVector2D(1, 1);
			UV0[2] = FVector2D(1, 0);
			UV0[3] = FVector2D(0, 0);

			Triangles.Reserve(6);
			AppendFaceIndices(0, 1, 2, 3, Triangles, false);
		}
		else if (LayerDesc.HasShape<FCylinderLayer>())
		{
			const FCylinderLayer& CylinderProps = LayerDesc.GetShape<FCylinderLayer>();
			const float CylinderScale = 0.99f;

			const FVector XAxis = FVector(1, 0, 0);
			const FVector YAxis = FVector(0, 1, 0);
			const FVector HalfHeight = FVector(0, 0, CylinderProps.Height / 2);

			const float ArcAngle = CylinderProps.OverlayArc / CylinderProps.Radius;
			const int Sides = (int)((ArcAngle * 180) / (PI * 5)); // one triangle every 10 degrees of cylinder for a good-cheap approximation
			Vertices.Init(FVector::ZeroVector, 2 * (Sides + 1));
			UV0.Init(FVector2D::ZeroVector, 2 * (Sides + 1));
			Triangles.Init(0, Sides * 6);

			float CurrentAngle = -ArcAngle / 2;
			const float AngleStep = ArcAngle / Sides;

			for (int Side = 0; Side < Sides + 1; Side++)
			{
				FVector MidVertex = CylinderProps.Radius * (FMath::Cos(CurrentAngle) * XAxis + FMath::Sin(CurrentAngle) * YAxis);
				Vertices[2 * Side] = (MidVertex - HalfHeight) * CylinderScale;
				Vertices[(2 * Side) + 1] = (MidVertex + HalfHeight) * CylinderScale;

				UV0[2 * Side] = FVector2D(1 - (Side / (float)Sides), 0);
				UV0[(2 * Side) + 1] = FVector2D(1 - (Side / (float)Sides), 1);

				CurrentAngle += AngleStep;

				if (Side < Sides)
				{
					Triangles[6 * Side + 0] = 2 * Side;
					Triangles[6 * Side + 2] = 2 * Side + 1;
					Triangles[6 * Side + 1] = 2 * (Side + 1) + 1;
					Triangles[6 * Side + 3] = 2 * Side;
					Triangles[6 * Side + 5] = 2 * (Side + 1) + 1;
					Triangles[6 * Side + 4] = 2 * (Side + 1);
				}
			}
		}
		else if (LayerDesc.HasShape<FCubemapLayer>())
		{
			const float CubemapScale = 1000;
			Vertices.Init(FVector::ZeroVector, 8);
			Vertices[0] = FVector(-1.0, -1.0, -1.0) * CubemapScale;
			Vertices[1] = FVector(-1.0, -1.0, 1.0) * CubemapScale;
			Vertices[2] = FVector(-1.0, 1.0, -1.0) * CubemapScale;
			Vertices[3] = FVector(-1.0, 1.0, 1.0) * CubemapScale;
			Vertices[4] = FVector(1.0, -1.0, -1.0) * CubemapScale;
			Vertices[5] = FVector(1.0, -1.0, 1.0) * CubemapScale;
			Vertices[6] = FVector(1.0, 1.0, -1.0) * CubemapScale;
			Vertices[7] = FVector(1.0, 1.0, 1.0) * CubemapScale;

			Triangles.Reserve(24);
			AppendFaceIndices(0, 1, 3, 2, Triangles, false);
			AppendFaceIndices(4, 5, 7, 6, Triangles, true);
			AppendFaceIndices(0, 1, 5, 4, Triangles, true);
			AppendFaceIndices(2, 3, 7, 6, Triangles, false);
			AppendFaceIndices(0, 2, 6, 4, Triangles, false);
			AppendFaceIndices(1, 3, 7, 5, Triangles, true);
		}
	}

} // namespace OculusXRHMD

#endif // OCULUS_HMD_SUPPORTED_PLATFORMS
