// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>

#include "scfa/core/containers/FastVector.h"
#include "moho/entity/SEntAttachInfo.h"
#include "moho/math/VMatrix4.h"
#include "moho/effects/rendering/IEffect.h"

namespace moho
{

  class CEffectImpl : public IEffect
  {
  public:
    /**
     * Saves this object's members.
     */
    void MemberSerialize(scfa::WriteArchive* archive) const;

    /**
     * Loads this object's members.
     */
    void MemberDeserialize(scfa::ReadArchive* archive);

    static scfa::RType* sType;

    /**
     * Initializes effect parameter inline vectors, detached entity attachment
     * state, and identity matrix defaults.
     */
    CEffectImpl();

    /**
     * Initializes one manager-bound effect lane using `IEffect` manager/script constructor flow, then seeds the same
     * inline-vector and attachment defaults as the no-arg constructor.
     */
    CEffectImpl(CEffectManagerImpl* manager, int scriptObjectToken);

    ~CEffectImpl() override;

    void OnInit(std::int32_t paramIndex, const char* paramName) override;

    fa::string* GetStringParam(std::int32_t paramIndex) override;

    CParticleTexture** GetTextureParam(CParticleTexture** outTexture, std::int32_t paramIndex) override;

    float GetFloatParam(std::int32_t paramIndex) override;

    moho::math::Vector3f* GetVectorParam(moho::math::Vector3f* outValue, std::int32_t paramIndex) override;

    Vector4f* GetQuatParam(Vector4f* outValue, std::int32_t paramIndex) override;

    SEfxCurve* GetCurveParam(std::int32_t paramIndex) override;

    void SetFloatParam(std::int32_t paramIndex, float value) override;

    void SetVectorParam(std::int32_t paramIndex, const moho::math::Vector3f* value) override;

    void SetNParam(std::int32_t paramIndex, const float* values, std::int32_t valueCount) override;

    void SetCurveParam(std::int32_t paramIndex, const SEfxCurve* curve) override;

    void SetEntity(Entity* entity) override;

    void SetBone(Entity* entity, std::int32_t boneIndex) override;

    virtual void Invalidate(std::int32_t paramIndex, std::int32_t valueCount);

    virtual void Invalidate2(std::int32_t paramIndex);

    virtual void Interpolate();

    /**
     * Returns cached reflection descriptor for `CEffectImpl`.
     */
    [[nodiscard]]
    static scfa::RType* StaticGetClass();

  public:
    scfa::fastvector_n<float, 26> mParams;
    scfa::fastvector_n<CParticleTexture*, 2> mParticleTextures;
    scfa::fastvector_n<fa::string, 2> mStrings;
    SEntAttachInfo mEntityInfo;
    std::uint8_t mNewAttachment;
    std::uint8_t mFidelities = 0x7u; // EFFECT_Fidelities of its blueprint; in the padding here, and not saved
    VMatrix4 mMatrix;
  };
} // namespace moho
