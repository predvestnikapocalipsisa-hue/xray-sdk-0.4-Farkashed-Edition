#include "../../../Editors/XrECore/stdafx.h"
#include "../../../Editors/XrECore/Editor/EditObject.h"
#include "../../../Editors/XrECore/Editor/EditMesh.h"
#include "../../../Editors/XrECore/Editor/GeometryRepair.h"
#include <iostream>
#include <limits>
#include <stdexcept>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

class TestMesh : public CEditableMesh
{
public:
    explicit TestMesh(CEditableObject* object) : CEditableMesh(object) {}
    TestMesh(CEditableObject* object, CSurface* surface) : CEditableMesh(object)
    {
        SetName("repair-test");
        m_VertCount = 7;
        m_Vertices = xr_alloc<Fvector>(m_VertCount);
        m_Vertices[0].set(0, 0, 0);
        m_Vertices[1].set(1, 0, 0);
        m_Vertices[2].set(0, 1, 0);
        m_Vertices[3].set(0, 0, 1);
        m_Vertices[4].set(std::numeric_limits<float>::quiet_NaN(), 0, 0);
        m_Vertices[5].set(2, 0, 0);
        m_Vertices[6].set(9, 9, 9); // unused
        m_FaceCount = 7;
        m_Faces = xr_alloc<st_Face>(m_FaceCount);
        // valid, repeated corner, valid reverse winding, NaN, collinear,
        // invalid position index, invalid UV reference.
        const int indices[7][3] = {{0,1,2},{0,0,1},{2,1,0},{0,4,1},{0,1,5},{0,99,2},{0,1,3}};
        auto* map = xr_new<st_VMap>("uv");
        for (u32 v = 0; v < m_VertCount; ++v)
        {
            map->appendUV(float(v), float(v) + 0.25f);
            map->appendVI(v);
            st_VMapPtLst ref;
            ref.count = 1;
            ref.pts = xr_alloc<st_VMapPt>(1);
            ref.pts[0].vmap_index = 0;
            ref.pts[0].index = v;
            m_VMRefs.push_back(ref);
        }
        m_VMaps.push_back(map);
        m_SmoothGroups = xr_alloc<u32>(m_FaceCount);
        for (u32 f = 0; f < m_FaceCount; ++f)
        {
            for (int k = 0; k < 3; ++k)
            {
                m_Faces[f].pv[k].pindex = indices[f][k];
                m_Faces[f].pv[k].vmref = indices[f][k] == 99 ? 0 : indices[f][k];
            }
            m_SmoothGroups[f] = 0; // opposing faces cancel their smooth sum
            m_SurfFaces[surface].push_back(f);
        }
        m_Faces[6].pv[2].vmref = 999;
    }

    void Check()
    {
        Require(m_FaceCount == 2 && m_VertCount == 3, "bad topology compaction");
        Require(m_VMRefs.size() == 6, "unused map references survived");
        Require(m_SurfFaces.begin()->second.size() == 2 && m_SurfFaces.begin()->second[1] == 1,
            "material indices were not remapped");
        const Fvector2* uv[3];
        GetFaceTC(1, uv);
        Require(uv[0]->x == 2 && uv[1]->x == 1 && uv[2]->x == 0, "UVs changed during compaction");
        Fmatrix world;
        world.identity();
        GenerateVNormals(&world); // No Tools/debug draw is present: recovery must be silent.
        Require(m_VertexNormals[0].z > 0.99f && m_VertexNormals[3].z < -0.99f,
            "opposite faces must fall back to their own normals");
        UnloadVNormals();
        CEditableMesh::m_bDraftMeshMode = TRUE;
        GenerateVNormals(nullptr);
        Require(m_VertexNormals[3].z < -0.99f, "draft shading borrowed an unrelated face normal");
        UnloadVNormals();
        CEditableMesh::m_bDraftMeshMode = FALSE;
    }
};

int main()
{
    Memory._initialize();
    try
    {
        {
            CEditableObject object("geometry-test");
            CSurface surface;
            surface.SetName("surface");
            object.Surfaces().push_back(&surface);
            TestMesh mesh(&object, &surface);
            CCustomPreferences preferences;
            EPrefs = &preferences;
            preferences.object_flags.set(epoDeffLoadRB | epoDeffLoadCF, true);
            CMemoryWriter damaged;
            mesh.SaveMesh(damaged);
            IReader damaged_reader(damaged.pointer(), damaged.size());
            TestMesh automatically_loaded(&object);
            Require(automatically_loaded.LoadMesh(damaged_reader), "automatic repair during load failed");
            automatically_loaded.Check();
            Require(mesh.RepairGeometry(), "repair failed");
            mesh.Check();
            Require(mesh.RepairGeometry(), "second repair failed");
            mesh.RebuildVMaps();
            mesh.Check();
            Require(object.m_GeometryRepaired && object.IsModified(), "repair not scheduled for saving");
            CMemoryWriter saved;
            mesh.SaveMesh(saved);
            IReader reader(saved.pointer(), saved.size());
            TestMesh loaded(&object);
            Require(loaded.LoadMesh(reader), "repaired mesh could not be loaded again");
            loaded.Check();
            EPrefs = nullptr;
            object.Surfaces().clear(); // The test owns its stack surface.
        }
        Fvector a, b, c, normal;
        a.set(0, 0, 0); b.set(100000000, 1, 0); c.set(100000000, 2, 0);
        Require(GeometryRepair::TriangleArea(a,b,c) == 50000000.0, "thin triangle lost its area");
        Require(GeometryRepair::FaceNormal(a,b,c,normal) && normal.z > 0.99f, "thin triangle normal failed");
        b.set(1e30f, 0, 0); c.set(0, 1e30f, 0);
        Require(GeometryRepair::FaceNormal(a,b,c,normal) && normal.z > 0.99f, "large triangle normal overflowed");
        b.set(1e-30f, 0, 0); c.set(0, 1e-30f, 0);
        Require(GeometryRepair::FaceNormal(a,b,c,normal) && normal.z > 0.99f, "small triangle normal underflowed");
        IntVec remap, faces;
        remap.push_back(-1); remap.push_back(0); remap.push_back(-1); remap.push_back(1); remap.push_back(2);
        for (int f = 0; f < 5; ++f) faces.push_back(f);
        GeometryRepair::RemapFaces(faces, remap);
        Require(faces.size() == 3 && faces[0] == 0 && faces[1] == 1 && faces[2] == 2,
            "multiple face deletion shifted the wrong indices");
        std::cout << "PASS: topology, UV preservation, opposite normals, draft shading, repeated repair, thin/large/tiny triangles, material remapping\n";
        // Shared strings in the scopes above have been released.
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
