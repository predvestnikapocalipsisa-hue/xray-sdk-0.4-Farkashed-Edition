#pragma once

#include "../../XrECore/Editor/ObjectPreview.h"

// A group of the library (.group) for the preview. The file is read without the scene: its objects are created
// for the preview only and never reach the level.
class CPreviewGroup : public CPreviewDrawable
{
public:
	CPreviewGroup() {}
	~CPreviewGroup() { Clear(); }

	bool Set(LPCSTR name);
	void Clear();
	bool Is(LPCSTR name) const { return name && m_Name == name; }
	LPCSTR Name() const { return m_Name.c_str(); }
	int Count() const { return int(m_Objects.size()); }

	virtual bool GetBox(Fbox &box);
	virtual void Draw(const Fmatrix &world, int priority, bool strict);

private:
	CPreviewGroup(const CPreviewGroup &);
	CPreviewGroup &operator=(const CPreviewGroup &);
	bool Collect(CCustomObject *object);

	xr_string m_Name;
	xr_vector<CCustomObject *> m_Objects;
};

// 3D icons of the library: objects, game models, particle systems and groups. An icon is rendered once
// and kept on disk until its source changes. Keys are names of library objects, or names with a kind:
// "ogf:name" (a game model), "ps:name" (a particle system), "grp:name" (a group).
class CObjectIcons
{
public:
	CObjectIcons();
	~CObjectIcons();

	// Null while the icon is not ready. Alpha grows from 0 to 1 after the icon appears.
	ImTextureID Get(LPCSTR key, float &alpha);
	bool IsFailed(LPCSTR key) const;
	void Clear();

private:
	struct SIcon
	{
		IDirect3DTexture9 *texture;
		double born;
		int frame;
		bool failed;
		SIcon() : texture(nullptr), born(0), frame(0), failed(false) {}
	};
	typedef xr_map<xr_string, SIcon> IconMap;

	bool CacheName(LPCSTR key, string_path &path) const;
	IDirect3DTexture9 *Create(LPCSTR key, LPCSTR path);
	void Evict(int frame);

	IconMap m_Icons;
	CObjectPreview m_Preview;
	int m_Frame;
	double m_Resume; // icons are not created before this time
	CTimer m_Budget;
};

// What a key of CObjectIcons names: the kind and the name without its prefix
enum EIconKind
{
	ikObject,
	ikModel,
	ikParticles,
	ikGroup
};
EIconKind IconKind(LPCSTR key, LPCSTR &name);
