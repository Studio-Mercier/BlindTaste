// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#include "OculusXRTextureHelpers.h"

#if OCULUS_HMD_SUPPORTED_PLATFORMS
#include "ScreenRendering.h"
#include "PipelineStateCache.h"
#include "ClearQuad.h"
#include "OculusShaders.h"
#include "CommonRenderResources.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"

#if !UE_VERSION_OLDER_THAN(5, 6, 0)
#include "XRCopyTexture.h"
#endif

#if !UE_VERSION_OLDER_THAN(5, 8, 0)
#include "XRShaders.h"
#endif

#define VULKAN_CUBEMAP_POSITIVE_Y 2
#define VULKAN_CUBEMAP_NEGATIVE_Y 3

namespace OculusXRHMD
{
	/**
	 * A pixel shader for rendering a textured screen element with mip maps and array slice.
	 */
	class FScreenPSMipLevelArray : public FGlobalShader
	{
		DECLARE_SHADER_TYPE(FScreenPSMipLevelArray, Global);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return true; }

		FScreenPSMipLevelArray(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
			: FGlobalShader(Initializer)
		{
			InTexture.Bind(Initializer.ParameterMap, TEXT("InTexture"), SPF_Mandatory);
			InTextureSampler.Bind(Initializer.ParameterMap, TEXT("InTextureSampler"));
			InMipLevelParameter.Bind(Initializer.ParameterMap, TEXT("MipLevel"));
			InArraySliceParameter.Bind(Initializer.ParameterMap, TEXT("ArraySlice"));
		}
		FScreenPSMipLevelArray() {}

		void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FTexture* Texture, int ArraySlice, int MipLevel)
		{
			SetTextureParameter(BatchedParameters, InTexture, InTextureSampler, Texture);
			SetShaderValue(BatchedParameters, InMipLevelParameter, MipLevel);
			SetShaderValue(BatchedParameters, InArraySliceParameter, ArraySlice);
		}

		void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, FRHISamplerState* SamplerStateRHI, FRHITexture* TextureRHI, int ArraySlice, int MipLevel)
		{
			SetTextureParameter(BatchedParameters, InTexture, InTextureSampler, SamplerStateRHI, TextureRHI);
			SetShaderValue(BatchedParameters, InMipLevelParameter, MipLevel);
			SetShaderValue(BatchedParameters, InArraySliceParameter, ArraySlice);
		}

	private:
		LAYOUT_FIELD(FShaderResourceParameter, InTexture);
		LAYOUT_FIELD(FShaderResourceParameter, InTextureSampler);
		LAYOUT_FIELD(FShaderParameter, InMipLevelParameter);
		LAYOUT_FIELD(FShaderParameter, InArraySliceParameter);
	};
	IMPLEMENT_SHADER_TYPE(, FScreenPSMipLevelArray, TEXT("/Plugin/OculusXR/Private/ScreenPixelShaderArraySlice.usf"), TEXT("MainMipLevel"), SF_Pixel);

	/**
	 * A pixel shader for rendering a textured screen element with mip maps and array slice.
	 */
	class FScreenPSsRGBSourceMipLevelArray : public FGlobalShader
	{
		DECLARE_SHADER_TYPE(FScreenPSsRGBSourceMipLevelArray, Global);

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return true; }

		FScreenPSsRGBSourceMipLevelArray(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
			: FGlobalShader(Initializer)
		{
			InTexture.Bind(Initializer.ParameterMap, TEXT("InTexture"), SPF_Mandatory);
			InTextureSampler.Bind(Initializer.ParameterMap, TEXT("InTextureSampler"));
			InMipLevelParameter.Bind(Initializer.ParameterMap, TEXT("MipLevel"));
			InArraySliceParameter.Bind(Initializer.ParameterMap, TEXT("ArraySlice"));
		}
		FScreenPSsRGBSourceMipLevelArray() {}

		void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FTexture* Texture, int ArraySlice, int MipLevel)
		{
			SetTextureParameter(BatchedParameters, InTexture, InTextureSampler, Texture);
			SetShaderValue(BatchedParameters, InMipLevelParameter, MipLevel);
			SetShaderValue(BatchedParameters, InArraySliceParameter, ArraySlice);
		}

		void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, FRHISamplerState* SamplerStateRHI, FRHITexture* TextureRHI, int ArraySlice, int MipLevel)
		{
			SetTextureParameter(BatchedParameters, InTexture, InTextureSampler, SamplerStateRHI, TextureRHI);
			SetShaderValue(BatchedParameters, InMipLevelParameter, MipLevel);
			SetShaderValue(BatchedParameters, InArraySliceParameter, ArraySlice);
		}

	private:
		LAYOUT_FIELD(FShaderResourceParameter, InTexture);
		LAYOUT_FIELD(FShaderResourceParameter, InTextureSampler);
		LAYOUT_FIELD(FShaderParameter, InMipLevelParameter);
		LAYOUT_FIELD(FShaderParameter, InArraySliceParameter);
	};
	IMPLEMENT_SHADER_TYPE(, FScreenPSsRGBSourceMipLevelArray, TEXT("/Plugin/OculusXR/Private/ScreenPixelShaderArraySlice.usf"), TEXT("MainsRGBSourceMipLevel"), SF_Pixel);

	void CopyTexture_RenderThread(FRHICommandListImmediate& RHICmdList, IRendererModule* RendererModule, FRHITexture* DstTexture, FRHITexture* SrcTexture, FStaticFeatureLevel FeatureLevel, bool bUsingVulkan,
		FIntRect DstRect, FIntRect SrcRect, bool bAlphaPremultiply, bool bNoAlphaWrite, bool bInvertY, bool sRGBSource, bool bInvertAlpha)
	{
		CheckInRenderThread(RHICmdList);

		FIntPoint DstSize;
		FIntPoint SrcSize;

		if (DstTexture->GetDesc().IsTexture2D() && SrcTexture->GetDesc().IsTexture2D())
		{
			DstSize = FIntPoint(DstTexture->GetSizeX(), DstTexture->GetSizeY());
			SrcSize = FIntPoint(SrcTexture->GetSizeX(), SrcTexture->GetSizeY());
		}
		else if (DstTexture->GetDesc().IsTextureCube() && SrcTexture->GetDesc().IsTextureCube())
		{
			DstSize = FIntPoint(DstTexture->GetSize(), DstTexture->GetSize());
			SrcSize = FIntPoint(SrcTexture->GetSize(), SrcTexture->GetSize());
		}
		else
		{
			return;
		}

		if (DstRect.IsEmpty())
		{
			DstRect = FIntRect(FIntPoint::ZeroValue, DstSize);
		}

		if (SrcRect.IsEmpty())
		{
			SrcRect = FIntRect(FIntPoint::ZeroValue, SrcSize);
		}

		const uint32 ViewportWidth = DstRect.Width();
		const uint32 ViewportHeight = DstRect.Height();
		const FIntPoint TargetSize(ViewportWidth, ViewportHeight);
		float U = SrcRect.Min.X / (float)SrcSize.X;
		float V = SrcRect.Min.Y / (float)SrcSize.Y;
		float USize = SrcRect.Width() / (float)SrcSize.X;
		float VSize = SrcRect.Height() / (float)SrcSize.Y;

#if PLATFORM_ANDROID // on android, top-left isn't 0/0 but 1/0.
		if (bInvertY)
		{
			V = 1.0f - V;
			VSize = -VSize;
		}
#endif

		FRHITexture* SrcTextureRHI = SrcTexture;
		RHICmdList.Transition(FRHITransitionInfo(SrcTextureRHI, ERHIAccess::Unknown, ERHIAccess::SRVGraphics));
		FGraphicsPipelineStateInitializer GraphicsPSOInit;

		if (bInvertAlpha)
		{
			// write RGBA, RGB = src.rgb * 1 + dst.rgb * 0, A = src.a * 0 + dst.a * (1 - src.a)
			GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_Zero, BO_Add, BF_Zero, BF_InverseSourceAlpha>::GetRHI();
		}
		else if (bAlphaPremultiply)
		{
			if (bNoAlphaWrite)
			{
				// for quads, write RGB, RGB = src.rgb * 1 + dst.rgb * 0
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_Zero, BO_Add, BF_One, BF_Zero>::GetRHI();
			}
			else
			{
				// for quads, write RGBA, RGB = src.rgb * src.a + dst.rgb * 0, A = src.a + dst.a * 0
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_Zero, BO_Add, BF_One, BF_Zero>::GetRHI();
			}
		}
		else
		{
			if (bNoAlphaWrite)
			{
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB>::GetRHI();
			}
			else
			{
				// for mirror window, write RGBA, RGB = src.rgb * src.a + dst.rgb * (1 - src.a), A = src.a * 1 + dst.a * (1 - src a)
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
			}
		}

		GraphicsPSOInit.RasterizerState = TStaticRasterizerState<>::GetRHI();
		GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		GraphicsPSOInit.PrimitiveType = PT_TriangleList;

		auto ShaderMap = GetGlobalShaderMap(FeatureLevel);
		TShaderMapRef<FScreenVS> VertexShader(ShaderMap);
		GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GFilterVertexDeclaration.VertexDeclarationRHI;
		GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();

		if (DstTexture->GetDesc().IsTexture2D())
		{
			sRGBSource &= EnumHasAnyFlags(SrcTexture->GetFlags(), TexCreate_SRGB);

			// Need to copy over mip maps on Android since they are not generated like they are on PC
#if PLATFORM_ANDROID
			uint32 NumMips = SrcTexture->GetNumMips();
#else
			uint32 NumMips = 1;
#endif

			const bool bUseTexArrayShader = SrcTexture->GetDesc().IsTextureArray() && DstTexture->GetDesc().IsTextureArray();
			const int32 SliceCount = bUseTexArrayShader ? FMath::Min(SrcTexture->GetDesc().ArraySize, DstTexture->GetDesc().ArraySize) : 1;

			for (uint32 MipIndex = 0; MipIndex < NumMips; MipIndex++)
			{
				FRHIRenderPassInfo RPInfo(DstTexture, ERenderTargetActions::Load_Store);
				RPInfo.ColorRenderTargets[0].MipIndex = MipIndex;

				for (int32 SliceIndex = 0; SliceIndex < SliceCount; ++SliceIndex)
				{
					RPInfo.ColorRenderTargets[0].ArraySlice = SliceIndex;

					RHICmdList.BeginRenderPass(RPInfo, TEXT("CopyTexture"));
					{
						const uint32 MipViewportWidth = ViewportWidth >> MipIndex;
						const uint32 MipViewportHeight = ViewportHeight >> MipIndex;
						const FIntPoint MipTargetSize(MipViewportWidth, MipViewportHeight);

						if (bNoAlphaWrite || bInvertAlpha)
						{
							RHICmdList.SetViewport(DstRect.Min.X, DstRect.Min.Y, 0.0f, DstRect.Max.X, DstRect.Max.Y, 1.0f);
							DrawClearQuad(RHICmdList, bAlphaPremultiply ? FLinearColor::Black : FLinearColor::White);
						}

						RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
						FRHISamplerState* SamplerState = DstRect.Size() == SrcRect.Size() ? TStaticSamplerState<SF_Point>::GetRHI() : TStaticSamplerState<SF_Bilinear>::GetRHI();

						if (!sRGBSource)
						{
							if (bUseTexArrayShader)
							{
								TShaderMapRef<FScreenPSMipLevelArray> PixelShader(ShaderMap);
								GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
								SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
								FRHIBatchedShaderParameters& BatchedParameters = RHICmdList.GetScratchShaderParameters();
								PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, SliceIndex, MipIndex);
								RHICmdList.SetBatchedShaderParameters(RHICmdList.GetBoundPixelShader(), BatchedParameters);
							}
							else
							{

								TShaderMapRef<FScreenPSMipLevel> PixelShader(ShaderMap);
								GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
								SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
#if UE_VERSION_OLDER_THAN(5, 3, 0)
								PixelShader->SetParameters(RHICmdList, SamplerState, SrcTextureRHI, MipIndex);
#else
								FRHIBatchedShaderParameters& BatchedParameters = RHICmdList.GetScratchShaderParameters();
								PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, MipIndex);
								RHICmdList.SetBatchedShaderParameters(RHICmdList.GetBoundPixelShader(), BatchedParameters);
#endif
							}
						}
						else
						{
							if (bUseTexArrayShader)
							{
								TShaderMapRef<FScreenPSsRGBSourceMipLevelArray> PixelShader(ShaderMap);
								GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
								SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
								FRHIBatchedShaderParameters& BatchedParameters = RHICmdList.GetScratchShaderParameters();
								PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, SliceIndex, MipIndex);
								RHICmdList.SetBatchedShaderParameters(RHICmdList.GetBoundPixelShader(), BatchedParameters);
							}
							else
							{
								TShaderMapRef<FScreenPSsRGBSourceMipLevel> PixelShader(ShaderMap);
								GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
								SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
#if UE_VERSION_OLDER_THAN(5, 3, 0)
								PixelShader->SetParameters(RHICmdList, SamplerState, SrcTextureRHI, MipIndex);
#else
								FRHIBatchedShaderParameters& BatchedParameters = RHICmdList.GetScratchShaderParameters();
								PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, MipIndex);
								RHICmdList.SetBatchedShaderParameters(RHICmdList.GetBoundPixelShader(), BatchedParameters);
#endif
							}
						}

						RHICmdList.SetViewport(DstRect.Min.X, DstRect.Min.Y, 0.0f, DstRect.Min.X + MipViewportWidth, DstRect.Min.Y + MipViewportHeight, 1.0f);

						RendererModule->DrawRectangle(
							RHICmdList,
							0, 0, MipViewportWidth, MipViewportHeight,
							U, V, USize, VSize,
							MipTargetSize,
							FIntPoint(1, 1),
							VertexShader,
							EDRF_Default);
					}
					RHICmdList.EndRenderPass();
				}
			}
		}
		else
		{
			for (int FaceIndex = 0; FaceIndex < 6; FaceIndex++)
			{
				FRHIRenderPassInfo RPInfo(DstTexture, ERenderTargetActions::Load_Store);

#if !UE_VERSION_OLDER_THAN(5, 8, 0) || ((defined(WITH_OCULUS_BRANCH) || defined(WITH_OPENXR_BRANCH)) && !UE_VERSION_OLDER_THAN(5, 6, 0))
				// On Vulkan the positive and negative Y faces of the cubemap need to be flipped,
				// which requires swapping the positive and negative Y faces indices and negating
				// y components
				const int FaceCount = 6;
				static const FMatrix44f DxFaceToSampleMatrix[FaceCount] = {
					FMatrix44f(
						FVector3f(0, 0, 1),
						FVector3f(0, 1, 0),
						FVector3f(1, 0, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(0, 0, -1),
						FVector3f(0, 1, 0),
						FVector3f(-1, 0, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, 0, 1),
						FVector3f(0, 1, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, 0, -1),
						FVector3f(0, -1, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, 1, 0),
						FVector3f(0, 0, -1),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(-1, 0, 0),
						FVector3f(0, 1, 0),
						FVector3f(0, 0, 1),
						FVector3f(0, 0, 0)),
				};

				static const FMatrix44f VulkanFaceToSampleMatrix[FaceCount] = {
					FMatrix44f(
						FVector3f(0, 0, 1),
						FVector3f(0, -1, 0),
						FVector3f(1, 0, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(0, 0, -1),
						FVector3f(0, -1, 0),
						FVector3f(-1, 0, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, 0, -1),
						FVector3f(0, 1, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, 0, 1),
						FVector3f(0, -1, 0),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(1, 0, 0),
						FVector3f(0, -1, 0),
						FVector3f(0, 0, -1),
						FVector3f(0, 0, 0)),
					FMatrix44f(
						FVector3f(-1, 0, 0),
						FVector3f(0, -1, 0),
						FVector3f(0, 0, 1),
						FVector3f(0, 0, 0)),
				};

				const FMatrix44f* FaceToSampleMatrix = bUsingVulkan ? VulkanFaceToSampleMatrix : DxFaceToSampleMatrix;

				RPInfo.ColorRenderTargets[0].ArraySlice = FaceIndex;
#else
				// On Vulkan the positive and negative Y faces of the cubemap need to be flipped
				if (bUsingVulkan)
				{
					int NewFaceIndex = 0;

					if (FaceIndex == VULKAN_CUBEMAP_POSITIVE_Y)
						NewFaceIndex = VULKAN_CUBEMAP_NEGATIVE_Y;
					else if (FaceIndex == VULKAN_CUBEMAP_NEGATIVE_Y)
						NewFaceIndex = VULKAN_CUBEMAP_POSITIVE_Y;
					else
						NewFaceIndex = FaceIndex;

					RPInfo.ColorRenderTargets[0].ArraySlice = NewFaceIndex;
				}
				else
				{
					RPInfo.ColorRenderTargets[0].ArraySlice = FaceIndex;
				}
#endif
				RHICmdList.BeginRenderPass(RPInfo, TEXT("CopyTextureFace"));
				{
					if (bNoAlphaWrite)
					{
						DrawClearQuad(RHICmdList, bAlphaPremultiply ? FLinearColor::Black : FLinearColor::White);
					}

					RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);

#if !UE_VERSION_OLDER_THAN(5, 8, 0)
					TShaderMapRef<FXRCubemapPS> PixelShader(ShaderMap);
#elif (defined(WITH_OCULUS_BRANCH) || defined(WITH_OPENXR_BRANCH)) && !UE_VERSION_OLDER_THAN(5, 6, 0)
					TShaderMapRef<FOculusOpenXRCubemapPS> PixelShader(ShaderMap);
#else
					TShaderMapRef<FOculusCubemapPS> PixelShader(ShaderMap);
#endif

					GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
					SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
					FRHISamplerState* SamplerState = DstRect.Size() == SrcRect.Size() ? TStaticSamplerState<SF_Point>::GetRHI() : TStaticSamplerState<SF_Bilinear>::GetRHI();
#if UE_VERSION_OLDER_THAN(5, 3, 0)
					PixelShader->SetParameters(RHICmdList, SamplerState, SrcTextureRHI, FaceIndex);
#else
					FRHIBatchedShaderParameters& BatchedParameters = RHICmdList.GetScratchShaderParameters();

#if !UE_VERSION_OLDER_THAN(5, 8, 0) || ((defined(WITH_OCULUS_BRANCH) || defined(WITH_OPENXR_BRANCH)) && !UE_VERSION_OLDER_THAN(5, 6, 0))
					check(FaceIndex < FaceCount);
					PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, FaceToSampleMatrix[FaceIndex]);
#else
					PixelShader->SetParameters(BatchedParameters, SamplerState, SrcTextureRHI, FaceIndex);
#endif
					RHICmdList.SetBatchedShaderParameters(RHICmdList.GetBoundPixelShader(), BatchedParameters);
#endif

					RHICmdList.SetViewport(DstRect.Min.X, DstRect.Min.Y, 0.0f, DstRect.Max.X, DstRect.Max.Y, 1.0f);

					RendererModule->DrawRectangle(
						RHICmdList,
						0, 0, ViewportWidth, ViewportHeight,
#if PLATFORM_ANDROID
						U, V, USize, VSize,
#else
						U, 1.0 - V, USize, -VSize,
#endif
						TargetSize,
						FIntPoint(1, 1),
						VertexShader,
						EDRF_Default);
				}
				RHICmdList.EndRenderPass();
			}
		}
	}

	void AddInvertTextureAlphaPass(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture, FRDGTextureRef TempTexture, const FIntRect& ViewportRect, FStaticFeatureLevel FeatureLevel, FStaticShaderPlatform ShaderPlatform)
	{
		{
			FRDGTextureRef SrcTexture = Texture;
			FRDGTextureRef DstTexture = TempTexture;
			const FIntRect SrcRect(ViewportRect);
			const FIntRect DstRect(0, 0, ViewportRect.Size().X, ViewportRect.Size().Y);

#if !UE_VERSION_OLDER_THAN(5, 6, 0)
			FXRCopyTextureOptions Options(FeatureLevel, ShaderPlatform);
			Options.BlendMod = EXRCopyTextureBlendModifier::InvertAlpha;
			AddXRCopyTexturePass(GraphBuilder, RDG_EVENT_NAME("OculusXRHMD_InvertAlpha"), SrcTexture, SrcRect, DstTexture, DstRect, Options);
#else
			AddPass(GraphBuilder, RDG_EVENT_NAME("OculusXR_InvertTextureAlpha"), [SrcTexture, DstTexture, SrcRect, DstRect](FRHICommandListImmediate& RHICmdList) {
				const bool bAlphaPremultiply = false;
				const bool bNoAlphaWrite = false;
				const bool bInvertSrcY = false;
				const bool sRGBSource = false;
				const bool bInvertAlpha = true;
				const bool bUsingVulkan = RHIGetInterfaceType() == ERHIInterfaceType::Vulkan;
				const FStaticFeatureLevel FeatureLevel = GMaxRHIFeatureLevel;

				static const FName RendererModuleName("Renderer");
				IRendererModule* RendererModulePtr = FModuleManager::GetModulePtr<IRendererModule>(RendererModuleName);

				CopyTexture_RenderThread(RHICmdList, RendererModulePtr, DstTexture->GetRHI(), SrcTexture->GetRHI(),
					FeatureLevel, bUsingVulkan, DstRect, SrcRect, bAlphaPremultiply, bNoAlphaWrite, bInvertSrcY, sRGBSource, bInvertAlpha);
			});
#endif
		}

		{
			FRHICopyTextureInfo CopyInfo;
			CopyInfo.Size = FIntVector(ViewportRect.Size().X, ViewportRect.Size().Y, 1);
			CopyInfo.SourcePosition = FIntVector::ZeroValue;
			CopyInfo.DestPosition = FIntVector(ViewportRect.Min.X, ViewportRect.Min.Y, 0);
			CopyInfo.SourceSliceIndex = 0;
			CopyInfo.DestSliceIndex = 0;

			FRDGTextureRef SrcTexture = TempTexture;
			FRDGTextureRef DstTexture = Texture;
			const FRHITextureDesc& SrcDesc = SrcTexture->Desc;
			const FRHITextureDesc& DstDesc = DstTexture->Desc;

			if (SrcDesc.IsTextureArray() && DstDesc.IsTextureArray())
			{
				CopyInfo.NumSlices = FMath::Min(SrcDesc.ArraySize, DstDesc.ArraySize);
			}

			::AddCopyTexturePass(GraphBuilder, SrcTexture, DstTexture, CopyInfo);
		}
	}

} // namespace OculusXRHMD

#endif // OCULUS_HMD_SUPPORTED_PLATFORMS
