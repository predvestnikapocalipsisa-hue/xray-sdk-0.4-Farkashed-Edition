#include "stdafx.h"
#include <memory>
#include <unordered_map>
bool SDKScriptSceneCaptureUndo();

// A state of the scene split into objects. States share equal data, so a step of the history
// costs as much as the objects changed by it. Undo compares the scene with a state and touches
// only the difference instead of loading everything again.
typedef std::shared_ptr<xr_vector<u8>> UndoBlob;

struct SUndoObject
{
	xr_string name;
	UndoBlob data; // chunks of a single object
};

struct SUndoTool
{
	ObjClassID cls;
	bool hasObjects;
	bool uniqueNames;
	UndoBlob own; // everything except of the objects
	xr_vector<SUndoObject> objects;
};

struct SUndoState
{
	UndoBlob levelOptions;
	UndoBlob level; // guid, owner
	xr_vector<xr_string> snapObjects;
	xr_vector<SUndoTool> tools;

	const SUndoTool* Find(ObjClassID cls) const
	{
		for (const SUndoTool& tool : tools)
			if (tool.cls == cls)
				return &tool;
		return nullptr;
	}
};

namespace
{
// Chunks of ESceneCustomOTool
const u32 ChunkObjectCount = 0x0002;
const u32 ChunkObjects = 0x0003;

typedef xr_vector<CCustomObject*> ObjectPointers;
typedef std::unordered_map<std::string, const SUndoObject*> ObjectsByName;

UndoBlob MakeBlob(const void* data, size_t size, const UndoBlob& previous)
{
	if (previous && previous->size() == size && (!size || !memcmp(&previous->front(), data, size)))
		return previous;
	UndoBlob blob = std::make_shared<xr_vector<u8>>(size);
	if (size)
		CopyMemory(&blob->front(), data, size);
	return blob;
}

bool Same(const UndoBlob& a, const UndoBlob& b)
{
	return a == b || (a && b && a->size() == b->size() && (a->empty() || !memcmp(&a->front(), &b->front(), a->size())));
}

ObjectsByName Names(const SUndoTool* tool)
{
	ObjectsByName names;
	if (tool)
		for (const SUndoObject& object : tool->objects)
			names[object.name.c_str()] = &object;
	return names;
}

// Calls callback(id, data, size) for the chunks, false when the stream is something else
template <typename T>
bool ForEachChunk(const u8* data, size_t size, T callback)
{
	size_t position = 0;
	while (position + 8 <= size)
	{
		const u32 id = *(const u32*)(data + position), length = *(const u32*)(data + position + 4);
		if ((id & CFS_CompressMark) || length > size - position - 8)
			return false;
		callback(id, data + position + 8, length);
		position += 8 + size_t(length);
	}
	return position == size;
}

struct SSavedTool
{
	u64 signature;
	UndoBlob own;
	xr_vector<xr_string> snapObjects;
	SSavedTool() : signature(0) {}
};

xr_map<ESceneToolBase*, SSavedTool>& SavedTools()
{
	static xr_map<ESceneToolBase*, SSavedTool> tools;
	return tools;
}

bool CaptureTool(ESceneToolBase* tool, ObjClassID cls, const SUndoTool* previous, SUndoTool& state, ObjectPointers* pointers)
{
	if (!tool->IsEnabled() || !tool->IsEditable() || !tool->IsNeedSave())
		return false;

	const u64 signature = tool->UndoSignature();
	SSavedTool& saved = SavedTools()[tool];
	if (signature && saved.signature == signature)
	{
		const xr_vector<xr_string> snap = tool->SnapObjectNames();
		if (snap != saved.snapObjects)
		{
			// The list is the only part that has changed
			const u32 snapChunk = tool->SnapObjectsChunk();
			CMemoryWriter stream;
			ForEachChunk(&saved.own->front(), saved.own->size(), [&](u32 id, const u8* data, u32 size) {
				if (id != snapChunk)
				{
					stream.w(data - 8, int(size + 8));
					return;
				}
				stream.open_chunk(id);
				stream.w_u32(u32(snap.size()));
				for (const xr_string& name : snap)
					stream.w_stringZ(name.c_str());
				stream.close_chunk();
			});
			saved.own = MakeBlob(stream.pointer(), stream.size(), previous ? previous->own : UndoBlob());
			saved.snapObjects = snap;
		}
		state.cls = cls;
		state.hasObjects = false;
		state.uniqueNames = true;
		state.own = saved.own;
		return true;
	}

	static CMemoryWriter writer;
	writer.clear();
	tool->SaveStream(writer);

	state.cls = cls;
	state.hasObjects = false;
	state.uniqueNames = true;
	const UndoBlob previousOwn = previous ? previous->own : UndoBlob();

	ESceneCustomOTool* objectTool = dynamic_cast<ESceneCustomOTool*>(tool);
	if (objectTool)
	{
		ObjectPointers list;
		ObjectList& objects = objectTool->GetObjects();
		for (ObjectIt it = objects.begin(); it != objects.end(); ++it)
			if (!(*it)->IsDeleted() && !(*it)->m_CO_Flags.test(CCustomObject::flObjectInGroup))
				list.push_back(*it);

		static xr_vector<u8> own;
		own.clear();
		std::unordered_map<std::string, bool> names;
		ObjectsByName previousNames; // filled when the order has changed
		bool valid = true;
		const bool parsed = ForEachChunk(writer.pointer(), writer.size(), [&](u32 id, const u8* data, u32 size) {
			if (id == ChunkObjects)
				valid = ForEachChunk(data, size, [&](u32, const u8* body, u32 length) {
					const size_t index = state.objects.size();
					if (index >= list.size())
					{
						valid = false;
						return;
					}
					SUndoObject object;
					object.name = list[index]->GetName();
					UndoBlob hint;
					if (previous)
					{
						if (index < previous->objects.size() && previous->objects[index].name == object.name)
							hint = previous->objects[index].data;
						else
						{
							if (previousNames.empty())
								previousNames = Names(previous);
							ObjectsByName::iterator found = previousNames.find(object.name.c_str());
							if (found != previousNames.end())
								hint = found->second->data;
						}
					}
					object.data = MakeBlob(body, length, hint);
					state.uniqueNames &= names.insert(std::make_pair(std::string(object.name.c_str()), true)).second;
					state.objects.push_back(object);
				}) && valid;
			else if (id != ChunkObjectCount)
				own.insert(own.end(), data - 8, data + size);
		});
		if (parsed && valid && state.objects.size() == list.size())
		{
			state.hasObjects = true;
			state.own = MakeBlob(own.empty() ? nullptr : &own.front(), own.size(), previousOwn);
			if (pointers)
				pointers->swap(list);
			return true;
		}
		state.objects.clear();
	}
	state.own = MakeBlob(writer.pointer(), writer.size(), previousOwn);
	saved.signature = signature;
	saved.own = signature ? state.own : UndoBlob();
	saved.snapObjects = tool->SnapObjectNames();
	return true;
}

// The stream the tool has been saved as, optionally without the objects
void BuildStream(const SUndoTool& state, bool objects, CMemoryWriter& writer)
{
	if (!state.own->empty())
		writer.w(&state.own->front(), int(state.own->size()));
	if (!state.hasObjects)
		return;
	writer.open_chunk(ChunkObjects);
	int count = 0;
	if (objects)
		for (const SUndoObject& object : state.objects)
		{
			writer.open_chunk(count++);
			writer.w(&object.data->front(), int(object.data->size()));
			writer.close_chunk();
		}
	writer.close_chunk();
	writer.w_chunk(ChunkObjectCount, &count, sizeof(count));
}

void LoadTool(ESceneToolBase* tool, const SUndoTool& state, bool objects)
{
	CMemoryWriter writer;
	BuildStream(state, objects, writer);
	IReader reader(writer.pointer(), int(writer.size()), 0);
	tool->LoadStream(reader);
}

// Body of the object without the class
bool ReadInPlace(CCustomObject* object, const UndoBlob& blob)
{
	IReader reader(&blob->front(), int(blob->size()), 0);
	IReader* body = reader.open_chunk(CHUNK_OBJECT_BODY);
	if (!body)
		return false;
	const bool result = object->ReloadStream(*body);
	body->close();
	return result;
}

// Names of the snap objects when nothing else differs
bool OnlySnapObjectsDiffer(u32 snapChunk, const UndoBlob& current, const UndoBlob& target, xr_vector<xr_string>& names)
{
	if (!snapChunk || current->empty() || target->empty())
		return false;
	xr_vector<u8> rest[2];
	const UndoBlob* blobs[2] = { &current, &target };
	bool found = false;
	for (int i = 0; i < 2; ++i)
	{
		const xr_vector<u8>& blob = **blobs[i];
		const bool parsed = ForEachChunk(&blob.front(), blob.size(), [&](u32 id, const u8* data, u32 size) {
			if (id != snapChunk)
				rest[i].insert(rest[i].end(), data - 8, data + size);
			else if (i == 1 && size >= sizeof(u32))
			{
				found = true;
				names.clear();
				for (const char *p = (const char*)data + sizeof(u32), *end = (const char*)data + size; p < end; p += names.back().size() + 1)
				{
					names.push_back(xr_string());
					names.back().assign(p, strnlen(p, end - p));
				}
			}
		});
		if (!parsed)
			return false;
	}
	return found && rest[0] == rest[1];
}

struct SChange
{
	xr_vector<std::pair<CCustomObject*, const SUndoObject*>> update;
	xr_vector<CCustomObject*> remove;
	xr_vector<const SUndoObject*> create;
	bool empty() const { return update.empty() && remove.empty() && create.empty(); }
	size_t size() const { return update.size() + remove.size() + create.size(); }
};

SChange Compare(const SUndoTool* current, const ObjectPointers& pointers, const SUndoTool* target)
{
	SChange change;
	const ObjectsByName currentNames = Names(current), targetNames = Names(target);
	xr_map<xr_string, bool> recreated;
	if (current)
		for (size_t i = 0; i < current->objects.size(); ++i)
		{
			const SUndoObject& object = current->objects[i];
			ObjectsByName::const_iterator found = targetNames.find(object.name.c_str());
			if (found == targetNames.end())
				change.remove.push_back(pointers[i]);
			else if (!Same(object.data, found->second->data))
			{
				if (pointers[i]->CanReloadStream())
					change.update.push_back(std::make_pair(pointers[i], found->second));
				else
				{
					change.remove.push_back(pointers[i]);
					recreated[object.name] = true;
				}
			}
		}
	if (target)
		for (const SUndoObject& object : target->objects)
			if (currentNames.find(object.name.c_str()) == currentNames.end() || recreated.find(object.name) != recreated.end())
				change.create.push_back(&object);
	return change;
}
}

std::shared_ptr<SUndoState> EScene::CaptureState(const SUndoState* previous)
{
	std::shared_ptr<SUndoState> state = std::make_shared<SUndoState>();
	CMemoryWriter writer;
	m_LevelOp.Save(writer);
	state->levelOptions = MakeBlob(writer.pointer(), writer.size(), previous ? previous->levelOptions : UndoBlob());

	writer.clear();
	writer.w(&m_GUID, sizeof(m_GUID));
	writer.w_stringZ(m_OwnerName);
	writer.w(&m_CreateTime, sizeof(m_CreateTime));
	state->level = MakeBlob(writer.pointer(), writer.size(), previous ? previous->level : UndoBlob());

	for (ObjectIt it = m_ESO_SnapObjects.begin(); it != m_ESO_SnapObjects.end(); ++it)
		state->snapObjects.push_back((*it)->GetName());

	for (SceneToolsMapPairIt it = m_SceneTools.begin(); it != m_SceneTools.end(); ++it)
	{
		if (it->first == OBJCLASS_DUMMY || !it->second)
			continue;
		SUndoTool tool;
		if (CaptureTool(it->second, it->first, previous ? previous->Find(it->first) : nullptr, tool, nullptr))
			state->tools.push_back(tool);
	}
	return state;
}

void EScene::ApplyState(const SUndoState& target)
{
	m_QuietLoad = true;
	size_t changes = 0;
	if (!ApplyDifference(target, changes))
	{
		// Names of objects are ambiguous: load everything
		Unload(TRUE);
		for (SceneToolsMapPairIt it = m_SceneTools.begin(); it != m_SceneTools.end(); ++it)
			if (it->first != OBJCLASS_DUMMY && it->second)
				if (const SUndoTool* tool = target.Find(it->first))
					LoadTool(it->second, *tool, true);
		SynchronizeObjects();
	}

	IReader options(&target.levelOptions->front(), int(target.levelOptions->size()), 0);
	m_LevelOp.Read(options);
	IReader level(&target.level->front(), int(target.level->size()), 0);
	// The camera is not a part of the history: it stays where the user looks
	level.r(&m_GUID, sizeof(m_GUID));
	level.r_stringZ(m_OwnerName);
	level.r(&m_CreateTime, sizeof(m_CreateTime));

	xr_vector<xr_string> snap;
	for (ObjectIt it = m_ESO_SnapObjects.begin(); it != m_ESO_SnapObjects.end(); ++it)
		snap.push_back((*it)->GetName());
	if (snap != target.snapObjects)
	{
		ClearSnapList(false);
		for (const xr_string& name : target.snapObjects)
			if (CCustomObject* object = FindObjectByName(name.c_str(), OBJCLASS_SCENEOBJECT))
				m_ESO_SnapObjects.push_back(object);
		UpdateSnapList();
	}
	m_QuietLoad = false;

	UI->UpdateScene(true);
	Modified();
	UI->RedrawScene();
}

bool EScene::ApplyDifference(const SUndoState& target, size_t& changes)
{
	struct SWork
	{
		ESceneToolBase* tool;
		const SUndoTool* target;
		SUndoTool current;
		bool captured;
		ObjectPointers pointers;
		SChange change;
	};
	xr_vector<SWork> works, dependents;
	for (SceneToolsMapPairIt it = m_SceneTools.begin(); it != m_SceneTools.end(); ++it)
	{
		if (it->first == OBJCLASS_DUMMY || !it->second || !it->second->IsEnabled() || !it->second->IsEditable())
			continue;
        const bool dependent = !dynamic_cast<ESceneCustomOTool*>(it->second) ||
            it->first == OBJCLASS_SECTOR || it->first == OBJCLASS_PORTAL;
        auto& queue = dependent ? dependents : works;
        queue.push_back(SWork());
        SWork& work = queue.back();
		work.tool = it->second;
		work.target = target.Find(it->first);
		work.captured = CaptureTool(it->second, it->first, work.target, work.current, &work.pointers);
		if (!dependent && ((work.captured && (!work.current.hasObjects || !work.current.uniqueNames)) ||
			(work.target && (!work.target->hasObjects || !work.target->uniqueNames))))
			return false;
	}

	// All removals come first: an object may move between tools (groups) under the same name
	for (SWork& work : works)
		work.change = Compare(work.captured ? &work.current : nullptr, work.pointers, work.target);
    bool geometryChanged = false;
    for (const auto& work : works)
        if ((work.tool->FClassID == OBJCLASS_SCENEOBJECT || work.tool->FClassID == OBJCLASS_GROUP) && !work.change.empty())
            geometryChanged = true;
	for (SWork& work : works)
		for (CCustomObject* object : work.change.remove)
		{
			RemoveObject(object, false, true);
			xr_delete(object);
		}

	for (SWork& work : works)
	{
		changes += work.change.size();
		for (auto& update : work.change.update)
		{
			ReadInPlace(update.first, update.second->data);
			update.first->OnSynchronize();
		}
		for (const SUndoObject* object : work.change.create)
		{
			IReader reader(&object->data->front(), int(object->data->size()), 0);
			CCustomObject* created = nullptr;
			if (!ReadObjectStream(reader, created))
				continue;
			AppendObject(created, false);
			created->OnSynchronize();
		}
		if (work.target && (!work.captured || !Same(work.current.own, work.target->own)))
			LoadTool(work.tool, *work.target, false);
	}

    // Restore dependents from their pre-change snapshots. Serializing a sector
    // after its mesh owner was removed would dereference freed library geometry.
    bool sectorsReplaced = false;
    for (SWork& dependent : dependents)
    {
        ESceneToolBase* tool = dependent.tool;
        const ObjClassID cls = tool->FClassID;
        const SUndoTool* wanted = dependent.target;
        SUndoTool& current = dependent.current;
        ObjectPointers& pointers = dependent.pointers;
        const bool captured = dependent.captured;
		if (!captured && !wanted)
			continue;

		if (cls == OBJCLASS_SECTOR && captured && wanted && current.hasObjects && wanted->hasObjects && current.uniqueNames &&
			wanted->uniqueNames && Same(current.own, wanted->own))
		{
			// Portals keep pointers to sectors, so sectors are modified in place
			SChange change = Compare(&current, pointers, wanted);
			if (change.remove.empty() && change.create.empty())
			{
                // Equal names/bytes do not imply equal mesh addresses after
                // object recreation. Rebind every surviving sector in place.
                if (geometryChanged)
                {
                    change.update.clear();
                    const auto byName = Names(wanted);
                    for (size_t i = 0; i < current.objects.size(); ++i)
                        change.update.push_back(std::make_pair(pointers[i], byName.at(current.objects[i].name.c_str())));
                }

				for (auto& update : change.update)
					static_cast<CSector*>(update.first)->ClearItems();
				for (auto& update : change.update)
				{
					ReadInPlace(update.first, update.second->data);
					update.first->OnSynchronize();
				}
				changes += change.size();
				continue;
			}
		}

		bool equal = captured && wanted && Same(current.own, wanted->own) && current.objects.size() == wanted->objects.size();
		for (size_t i = 0; equal && i < current.objects.size(); ++i)
			equal = current.objects[i].name == wanted->objects[i].name && Same(current.objects[i].data, wanted->objects[i].data);
		if (equal && !(cls == OBJCLASS_PORTAL && sectorsReplaced))
			continue;

		xr_vector<xr_string> snap;
		if (captured && wanted && OnlySnapObjectsDiffer(tool->SnapObjectsChunk(), current.own, wanted->own, snap))
		{
			std::unordered_map<std::string, CCustomObject*> statics;
			ObjectList& all = ListObj(OBJCLASS_SCENEOBJECT);
			for (ObjectIt object = all.begin(); object != all.end(); ++object)
				statics[(*object)->GetName()] = *object;
			ObjectList objects;
			for (const xr_string& name : snap)
			{
				auto object = statics.find(name.c_str());
				if (object != statics.end())
					objects.push_back(object->second);
			}
			tool->SetSnapObjects(objects);
			++changes;
			continue;
		}

		++changes;
		sectorsReplaced |= cls == OBJCLASS_SECTOR;
		tool->Clear();
		if (wanted)
			LoadTool(tool, *wanted, true);
		tool->OnSynchronize();
	}
	return true;
}

void EScene::UndoClear()
{
	m_RedoStack.clear();
	m_UndoStack.clear();
	for (const auto& tool : m_SceneTools)
		SavedTools().erase(tool.second);
}

void EScene::UndoSave()
{
    if (SDKScriptSceneCaptureUndo()) return;
	if (UI->GetEState() != esEditScene)
		return;
	Modified();
	UI->RedrawScene();

	if (0 == EPrefs->scene_undo_level)
		return;

	m_UndoStack.push_back(CaptureState(m_UndoStack.empty() ? nullptr : m_UndoStack.back().get()));
	m_RedoStack.clear();

	if (m_UndoStack.size() > EPrefs->scene_undo_level)
		m_UndoStack.pop_front();
}

bool EScene::Undo()
{
	if (m_UndoStack.size() > 1)
	{
		m_RedoStack.push_back(m_UndoStack.back());
		m_UndoStack.pop_back();

		if (m_RedoStack.size() > EPrefs->scene_undo_level)
			m_RedoStack.pop_front();

		CheckedApplyState(m_UndoStack.back(), "Undo");
		return true;
	}
	return false;
}

bool EScene::Redo()
{
	if (!m_RedoStack.empty())
	{
		std::shared_ptr<SUndoState> state = m_RedoStack.back();
		m_UndoStack.push_back(state);
		m_RedoStack.pop_back();

		if (m_UndoStack.size() > EPrefs->scene_undo_level)
			m_UndoStack.pop_front();

		CheckedApplyState(state, "Redo");
		return true;
	}
	return false;
}

void EScene::CheckedApplyState(std::shared_ptr<SUndoState> state, LPCSTR operation)
{
	static const bool check = !!strstr(GetCommandLineA(), "-undo_check");
	CTimer timer;
	timer.Start();
	ApplyState(*state);
	if (!check)
		return;

	// Self-test: the scene must be saved to the same data as the state
	const float time = timer.GetElapsed_sec() * 1000.f;
	timer.Start();
	std::shared_ptr<SUndoState> result = CaptureState(state.get());
	const float capture = timer.GetElapsed_sec() * 1000.f;
	int errors = 0;
	for (const SUndoTool& wanted : state->tools)
	{
		const SUndoTool* tool = result->Find(wanted.cls);
		ObjectsByName names = Names(tool);
		if (!tool || tool->objects.size() != wanted.objects.size() || !Same(tool->own, wanted.own))
		{
			Msg("! %s: tool %d differs (%d objects, %d expected)", operation, wanted.cls, tool ? int(tool->objects.size()) : -1, int(wanted.objects.size()));
			++errors;
		}
		for (const SUndoObject& object : wanted.objects)
		{
			ObjectsByName::iterator found = names.find(object.name.c_str());
			if (found == names.end() || !Same(found->second->data, object.data))
			{
				if (++errors < 20)
				{
					int offset = -1, sizeA = int(object.data->size()), sizeB = found == names.end() ? -1 : int(found->second->data->size());
					for (int i = 0; i < sizeA && i < sizeB; ++i)
						if ((*object.data)[i] != (*found->second->data)[i])
						{
							offset = i;
							break;
						}
					Msg("! %s: object '%s' of tool %d differs at %d (%d, %d bytes)", operation, object.name.c_str(), wanted.cls, offset, sizeA, sizeB);
					if (offset >= 0)
						for (int i = offset < 24 ? 0 : offset - 24; i < offset + 8 && i < sizeA && i < sizeB; ++i)
							Msg("    %d: %02x %02x %c", i, (*object.data)[i], (*found->second->data)[i], (*object.data)[i] > 32 && (*object.data)[i] < 127 ? (*object.data)[i] : '.');
				}
			}
		}
	}
	Msg("* %s: %.2f ms, capture %.2f ms, %d errors", operation, time, capture, errors);
	FlushLog();
}

//----------------------------------------------------
