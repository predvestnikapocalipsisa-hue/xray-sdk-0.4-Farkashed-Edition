#pragma once

#define SPAWNPOINT_VERSION 0x0017

// refs
class CSE_Visual;
class CSE_Motion;
class CObjectAnimator;
class ISE_Abstract;
namespace LevelRecovery { struct SpawnRecord; struct RespawnRecord; }



class CLE_Visual : private pureDrawUI
{
    virtual void OnDrawUI();

public:
    static bool g_tmp_lock;
    // Set to true once the user picks "No to all" on the "model not found"
    // prompt; subsequent missing-visual prompts are silently skipped until
    // this is reset (e.g. at the start of a fresh scene/level load).
    static bool g_NoToAll_MissingVisual;
    CSE_Visual* source;
    IRenderVisual* visual;
    shared_str compiledPreview, compiledOriginal;
    void OnChangeVisual();
    void StopAllAnimations();
    void PlayAnimation();
    void PlayAnimationFirstFrame();
    void PlayAnimationLastFrame();
    void PauseAnimation();

public:
    CLE_Visual(CSE_Visual* src);
    virtual ~CLE_Visual();
};
struct SSpawnLook;
class CSpawnPoint : public CCustomObject,
    public CPhysicsShellHolderEditorBase
{
    typedef CCustomObject inherited;

    friend class SceneBuilder;

public:
    class CLE_Motion
    {
    public:
        CSE_Motion* source;
        CObjectAnimator* animator;
        void OnChangeMotion();
        void PlayMotion();

    public:
        CLE_Motion(CSE_Motion* src);
        virtual ~CLE_Motion();
    };
    struct SSpawnData : public ISE_AbstractLEOwner
    {
        CLASS_ID m_ClassID;
        shared_str m_Profile;
        ISE_Abstract* m_Data;
        CLE_Visual* m_Visual;
        Flags8 m_flags;
        CLASS_ID m_CompiledClass = 0;
        // Keep CoP's private script state through editing and Undo snapshots.
        xr_vector<xr_string> m_SourceLtxTail;
        u32 m_SourceScriptVersion = u32(-1);
        xr_vector<CLE_Visual*> m_VisualHelpers;

        CLE_Motion* m_Motion;
        CSpawnPoint* m_owner;
        enum
        {
            eSDTypeRespawn = (1 << 0),
        };
        SSpawnData(CSpawnPoint* o)
        {
            m_ClassID = 0;
            m_Data = 0;
            m_Visual = 0;
            m_Motion = 0;
            m_owner = o;
            m_flags.zero();
        }
        ~SSpawnData()
        {
            Destroy();
        }
        void Create(LPCSTR entity_ref, CLASS_ID compiledClass = 0);
        void Destroy();
        void ReleaseDeviceVisuals();
        bool ReadPacket(NET_Packet& packet);
        void WritePacket(NET_Packet& packet);
        bool Valid() const { return m_Data; }

        bool LoadStream(IReader&);
        void SaveStream(IWriter&);
        bool LoadLTX(CInifile& ini, LPCSTR sect_name);
        void SaveLTX(CInifile& ini, LPCSTR sect_name);

        bool ExportGame(SExportStreams* F, CSpawnPoint* owner);

        void FillProp(LPCSTR pref, PropItemVec& values);

        void Render(bool bSelected, const Fmatrix& parent, int priority, bool strictB2F);
        u32 m_RenderFrame = 0; // visible models only are animated
        const struct SSpawnLook *m_Look = nullptr;
        u8 m_ModelPasses = 0;
        const void *m_PassesOf = nullptr;
        u8 ModelPasses();
        const struct SSpawnLook &Look();
        void RenderModel(bool bSelected, const Fmatrix &parent, int priority, bool strictB2F);
        void OnFrame();
        void OnAnimControlClick(ButtonValue* value, bool& bModif, bool& bSafe);

        virtual void get_bone_xform(LPCSTR name, Fmatrix& xform);
    };

    SSpawnData m_SpawnData;
    CCustomObject* m_AttachedObject;

    EPointType m_Type;
    shared_str m_rpProfile;
    union
    {
        struct
        {
            u8 m_RP_TeamID;
            u8 m_RP_Type;
            GameTypeChooser m_GameType;
        };
        struct
        {
            float m_EM_Radius;
            float m_EM_Power;
            float m_EM_ViewDist;
            u32 m_EM_FogColor;
            float m_EM_FogDensity;
            u32 m_EM_AmbientColor;
            u32 m_EM_SkyColor;
            u32 m_EM_HemiColor;
            Flags16 m_EM_Flags;
        };
    };

    shared_str SectionToEditor(shared_str);
    shared_str EditorToSection(shared_str);
    void OnProfileChange(PropValue* prop);
    void OnRPointTypeChange(PropValue* prop);

    void OnEnvModFlagChange(PropValue* prop);
    void OnFillChooseItems(ChooseValue*);
    void OnFillRespawnItemProfile(ChooseValue*);
    bool OnAppendObject(CCustomObject* object);

protected:
    virtual void SetPosition(const Fvector& pos);
    virtual void SetRotation(const Fvector& rot);
    virtual void SetScale(const Fvector& scale);

protected:
    virtual void Move(Fvector& amount);

public:
    CSpawnPoint(LPVOID data, LPCSTR name);
    void Construct(LPVOID data);
    virtual ~CSpawnPoint();
    virtual bool CanAttach() { return true; }

    bool RefCompare(LPCSTR ref);
    virtual LPCSTR RefName();

    bool CreateSpawnData(LPCSTR entity_ref, CLASS_ID compiledClass = 0);
    bool ImportCompiledSpawn(const LevelRecovery::SpawnRecord& record);
    bool ImportConfiguredNpc(LPCSTR section, const Fvector& position);
    bool PrepareCompiledVisual(const std::string& level, const std::string& meshes, const std::string& textures);
    void ImportCompiledRespawn(const LevelRecovery::RespawnRecord& record);
    virtual void Render(int priority, bool strictB2F);
    virtual u8 RenderPasses();
    void RenderMark();

    virtual bool RayPick(float& distance, const Fvector& start, const Fvector& direction, SRayPickInfo* pinf = NULL);
    virtual bool FrustumPick(const CFrustum& frustum);
    virtual bool GetBox(Fbox& box);

    virtual void OnFrame();
    void OnDeviceDestroy() override;
    void OnDeviceCreate() override;

    virtual void Select(int flag);

    virtual bool LoadStream(IReader&);
    virtual bool LoadLTX(CInifile& ini, LPCSTR sect_name);
    virtual void SaveStream(IWriter&);
    virtual void SaveLTX(CInifile& ini, LPCSTR sect_name);

    virtual bool ExportGame(SExportStreams* data);

    virtual void FillProp(LPCSTR pref, PropItemVec& values);

    bool AttachObject(CCustomObject* obj);
    void DetachObject();

    virtual bool OnChooseQuery(LPCSTR specific);
    virtual void OnSceneRemove();
    void UseSimulatePose();

public:
    virtual IKinematics* _BCL ObjectKinematics()
    {
        if (!m_SpawnData.m_Visual || !m_SpawnData.m_Visual->visual)
            return 0;
        return m_SpawnData.m_Visual->visual->dcast_PKinematics();
    }

private:
    virtual void OnUpdateTransform();

private:
    void RenderSimBox();
};
