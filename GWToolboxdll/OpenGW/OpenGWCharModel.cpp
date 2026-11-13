#include "stdafx.h"

#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Utilities/Hooker.h>

#include <filesystem>
#include <fstream>

#include <Logger.h>

#include "CharModels.h"
#include "OpenGWCharModel.h"

namespace {
    using OpenGWCharModels::Body;

    constexpr uintptr_t preferred_base = 0x400000;
    constexpr uintptr_t pregame_global_va = 0xc0b094;
    constexpr uintptr_t fill_pieces_va = 0x4b0000;
    constexpr uintptr_t set_appearance_va = 0x874200;
    constexpr uintptr_t pick_sequence_va = 0x874440;
    constexpr uintptr_t appearance_field_va = 0x813700;
    constexpr uintptr_t file_name_va = 0x4702e0;
    constexpr uintptr_t file_exists_va = 0x4706b0;
    constexpr uintptr_t resolve_va = 0x46fe70;
    constexpr uintptr_t close_handle_va = 0x46f9c0;
    constexpr uintptr_t load_va = 0x77c400;
    constexpr uintptr_t load_parted_va = 0x77c4d0;
    constexpr uintptr_t set_parts_va = 0x77c240;
    constexpr uintptr_t set_lit_va = 0x776810;
    constexpr uintptr_t set_scale_va = 0x7810f0;
    constexpr uintptr_t attach_slot_va = 0x775fd0;
    constexpr uintptr_t detach_va = 0x776aa0;
    constexpr uintptr_t advance_va = 0x780c50;
    constexpr uintptr_t place_va = 0x780fe0;

    constexpr uint32_t composite_tag = 0x636f6d70;
    constexpr uint32_t model_tag = 0x6d646c20;
    constexpr uint32_t profession_field = 3;

    constexpr size_t pregame_chars = 0xe0;
    constexpr size_t pregame_chars_count = 0xe8;
    constexpr size_t char_entry_size = 0x78;
    constexpr size_t char_entry_appearance = 0x0;
    constexpr size_t char_entry_model = 0x4c;
    constexpr size_t char_entry_name = 0x50;
    constexpr size_t composite_model = 0x8;
    constexpr size_t model_composite = 0xc;
    constexpr size_t model_rotation = 0x14;
    constexpr size_t model_drawn = 0x20;
    constexpr size_t model_drawn_count = 0x28;
    constexpr size_t model_extra = 0x58;
    constexpr size_t model_handle = 0x5c;
    constexpr size_t model_position = 0x6c;
    constexpr size_t model_time = 0xe8;

    using FillPieces_pt = void(__fastcall*)(uint8_t* pregame, void* edx, uint32_t index);
    using SetAppearance_pt = void(__fastcall*)(uint8_t* model, void* edx, uint32_t appearance);
    using PickSequence_pt = void(__fastcall*)(uint8_t* model, void* edx, uint32_t set, uint32_t flags);
    using AppearanceField_pt = uint32_t(__cdecl*)(uint32_t field, uint32_t appearance);
    using FileName_pt = void(__cdecl*)(uint32_t file, wchar_t* name);
    using FileExists_pt = uint32_t(__cdecl*)(void* archive, const wchar_t* name);
    using Resolve_pt = uint8_t*(__cdecl*)(void* handle, uint32_t tag);
    using CloseHandle_pt = void(__cdecl*)(void* handle);
    using Load_pt = void*(__cdecl*)(const wchar_t* name, float* position, uint32_t flags, uint32_t* textures);
    using SetParts_pt = void(__cdecl*)(void* handle, uint32_t count, const uint32_t* parts, uint32_t flags);
    using SetLit_pt = void(__cdecl*)(void* handle, uint32_t lit);
    using SetScale_pt = void(__cdecl*)(void* handle, float scale);
    using AttachSlot_pt = uint32_t(__cdecl*)(void* handle);
    using Detach_pt = void(__cdecl*)(void* handle, uint32_t slot, void* attached);
    using Advance_pt = void(__cdecl*)(void* handle, float time, void* drawn, uint32_t flags);
    using Place_pt = void(__cdecl*)(void* handle, float* position, float* rotation);

    FillPieces_pt FillPieces_Func = nullptr, FillPieces_Ret = nullptr;
    SetAppearance_pt SetAppearance_Func = nullptr, SetAppearance_Ret = nullptr;
    PickSequence_pt PickSequence_Func = nullptr;
    AppearanceField_pt AppearanceField_Func = nullptr;
    FileName_pt FileName_Func = nullptr;
    FileExists_pt FileExists_Func = nullptr;
    Resolve_pt Resolve_Func = nullptr;
    CloseHandle_pt CloseHandle_Func = nullptr;
    Load_pt Load_Func = nullptr, LoadParted_Func = nullptr;
    SetParts_pt SetParts_Func = nullptr;
    SetLit_pt SetLit_Func = nullptr;
    SetScale_pt SetScale_Func = nullptr;
    AttachSlot_pt AttachSlot_Func = nullptr;
    Detach_pt Detach_Func = nullptr;
    Advance_pt Advance_Func = nullptr;
    Place_pt Place_Func = nullptr;
    uint8_t** pregame_global = nullptr;
    std::map<uint32_t, Body> bodies;
    uint32_t missing_logged = 0;

    template <typename T>
    T& At(uint8_t* base, size_t offset)
    {
        return *reinterpret_cast<T*>(base + offset);
    }

    uintptr_t Rebased(uintptr_t va)
    {
        return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + (va - preferred_base);
    }

    template <typename T>
    void Bind(T& function, uintptr_t va)
    {
        function = reinterpret_cast<T>(Rebased(va));
    }

    bool StartsWith(uintptr_t va, std::initializer_list<uint8_t> bytes)
    {
        return std::equal(bytes.begin(), bytes.end(), reinterpret_cast<const uint8_t*>(Rebased(va)));
    }

    bool KnownBuild()
    {
        for (const auto va : {pick_sequence_va, appearance_field_va, file_name_va, file_exists_va, resolve_va, close_handle_va, load_va, load_parted_va, set_parts_va, set_lit_va, set_scale_va, attach_slot_va, detach_va, advance_va, place_va}) {
            if (!StartsWith(va, {0x55, 0x8b, 0xec})) return false;
        }
        return StartsWith(fill_pieces_va, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x14, 0x8b, 0x45, 0x08}) && StartsWith(set_appearance_va, {0x55, 0x8b, 0xec, 0x51, 0x8b, 0x45, 0x08, 0x53}) &&
               StartsWith(load_parted_va, {0x55, 0x8b, 0xec, 0x53, 0x8b, 0x5d, 0x14, 0x56}) && StartsWith(file_name_va, {0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x85});
    }

    std::filesystem::path BodiesPath()
    {
        HMODULE self = nullptr;
        wchar_t path[MAX_PATH * 2] = {};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&KnownBuild), &self)) return {};
        const auto length = GetModuleFileNameW(self, path, _countof(path));
        if (length == 0 || length >= _countof(path)) return {};
        return std::filesystem::path(path).parent_path() / L"charmodels.txt";
    }

    bool FileExists(uint32_t file)
    {
        wchar_t name[4] = {};
        FileName_Func(file, name);
        return FileExists_Func(nullptr, name) != 0;
    }

    bool FilesExist(uint32_t profession, const Body& body)
    {
        auto missing = FileExists(body.file) ? 0 : body.file;
        for (const auto part : body.parts) {
            if (!missing && !FileExists(part)) missing = part;
        }
        if (missing && !(missing_logged & 1u << profession)) {
            missing_logged |= 1u << profession;
            Log::Log("OpenGW character model: profession %u not worn: file %u is not in the client's data\n", profession, missing);
        }
        return !missing;
    }

    bool IsWorn(uint8_t* model)
    {
        const auto handle = At<void*>(model, model_handle);
        if (!handle) return false;
        const auto composite = Resolve_Func(At<void*>(model, model_composite), composite_tag);
        return Resolve_Func(handle, model_tag) != Resolve_Func(At<void*>(composite, composite_model), model_tag);
    }

    bool Wear(uint8_t* entry)
    {
        const auto model = At<uint8_t*>(entry, char_entry_model);
        if (!model || !At<wchar_t>(entry, char_entry_name) || !At<void*>(model, model_composite)) return false;
        const auto profession = AppearanceField_Func(profession_field, At<uint32_t>(entry, char_entry_appearance));
        const auto found = bodies.find(profession);
        if (found == bodies.end()) return false;
        if (IsWorn(model)) return true;
        const auto& body = found->second;
        if (!FilesExist(profession, body)) return false;
        wchar_t name[4] = {};
        FileName_Func(body.file, name);
        uint32_t textures[6] = {};
        const auto position = &At<float>(model, model_position);
        void* handle = nullptr;
        if (!body.parts.empty()) {
            handle = LoadParted_Func(name, position, 0, textures);
            SetParts_Func(handle, static_cast<uint32_t>(body.parts.size()), body.parts.data(), 0);
        }
        if (!handle) handle = Load_Func(name, position, 0, textures);
        if (!handle) return false;
        SetLit_Func(handle, 1);
        if (const auto scale = OpenGWCharModels::Scale(body.scale); scale != 0.f) SetScale_Func(handle, scale);
        const auto old = At<void*>(model, model_handle);
        if (const auto extra = At<void*>(model, model_extra)) {
            if (old) Detach_Func(old, AttachSlot_Func(extra), extra);
            CloseHandle_Func(extra);
            At<void*>(model, model_extra) = nullptr;
        }
        if (old) CloseHandle_Func(old);
        At<void*>(model, model_handle) = handle;
        PickSequence_Func(model, nullptr, 1, old ? 2 : 0);
        if (old) Advance_Func(handle, At<float>(model, model_time), nullptr, 0);
        Place_Func(handle, position, &At<float>(model, model_rotation));
        const auto drawn = At<void**>(model, model_drawn);
        for (uint32_t i = 0; i < At<uint32_t>(model, model_drawn_count); i++) CloseHandle_Func(drawn[i]);
        At<uint32_t>(model, model_drawn_count) = 0;
        Log::Log("OpenGW character model: profession %u wears file %u with %u parts (model object %p, handle %p)\n", profession, body.file, static_cast<uint32_t>(body.parts.size()), model, handle);
        return true;
    }

    uint8_t* Entry(uint8_t* pregame, uint32_t index)
    {
        if (!pregame || index >= At<uint32_t>(pregame, pregame_chars_count)) return nullptr;
        return At<uint8_t*>(pregame, pregame_chars) + index * char_entry_size;
    }

    void __fastcall OnFillPieces(uint8_t* pregame, void* edx, uint32_t index)
    {
        GW::Hook::EnterHook();
        const auto entry = Entry(pregame, index);
        if (!(entry && Wear(entry))) FillPieces_Ret(pregame, edx, index);
        GW::Hook::LeaveHook();
    }

    void __fastcall OnSetAppearance(uint8_t* model, void* edx, uint32_t appearance)
    {
        GW::Hook::EnterHook();
        SetAppearance_Ret(model, edx, appearance);
        const auto pregame = *pregame_global;
        const auto count = pregame ? At<uint32_t>(pregame, pregame_chars_count) : 0;
        for (uint32_t i = 0; i < count; i++) {
            const auto entry = Entry(pregame, i);
            if (At<uint8_t*>(entry, char_entry_model) == model) Wear(entry);
        }
        GW::Hook::LeaveHook();
    }
}

void OpenGWCharModel::Initialize()
{
    ToolboxModule::Initialize();
    const auto path = BodiesPath();
    std::ifstream file(path);
    if (!file) {
        Log::Log("OpenGW character model: no %ls: characters stay as the client builds them\n", path.c_str());
        return;
    }
    uint32_t refused = 0;
    bodies = OpenGWCharModels::Parse(file, refused);
    const auto known = KnownBuild();
    Log::Log("OpenGW character model: %u bodies read, %u lines refused; client build %s\n", static_cast<uint32_t>(bodies.size()), refused, known ? "known" : "unknown, not hooked");
    if (bodies.empty() || !known) return;
    pregame_global = reinterpret_cast<uint8_t**>(Rebased(pregame_global_va));
    Bind(FillPieces_Func, fill_pieces_va);
    Bind(SetAppearance_Func, set_appearance_va);
    Bind(PickSequence_Func, pick_sequence_va);
    Bind(AppearanceField_Func, appearance_field_va);
    Bind(FileName_Func, file_name_va);
    Bind(FileExists_Func, file_exists_va);
    Bind(Resolve_Func, resolve_va);
    Bind(CloseHandle_Func, close_handle_va);
    Bind(Load_Func, load_va);
    Bind(LoadParted_Func, load_parted_va);
    Bind(SetParts_Func, set_parts_va);
    Bind(SetLit_Func, set_lit_va);
    Bind(SetScale_Func, set_scale_va);
    Bind(AttachSlot_Func, attach_slot_va);
    Bind(Detach_Func, detach_va);
    Bind(Advance_Func, advance_va);
    Bind(Place_Func, place_va);
    GW::Hook::CreateHook((void**)&FillPieces_Func, OnFillPieces, reinterpret_cast<void**>(&FillPieces_Ret));
    GW::Hook::CreateHook((void**)&SetAppearance_Func, OnSetAppearance, reinterpret_cast<void**>(&SetAppearance_Ret));
    GW::Hook::EnableHooks(FillPieces_Func);
    GW::Hook::EnableHooks(SetAppearance_Func);
    GW::GameThread::Enqueue([] {
        const auto pregame = *pregame_global;
        const auto count = pregame ? At<uint32_t>(pregame, pregame_chars_count) : 0;
        Log::Log("OpenGW character model: %u characters on the screen at load\n", count);
        for (uint32_t i = 0; i < count; i++) Wear(Entry(pregame, i));
    });
}

void OpenGWCharModel::Terminate()
{
    if (FillPieces_Func) GW::Hook::RemoveHook(FillPieces_Func);
    if (SetAppearance_Func) GW::Hook::RemoveHook(SetAppearance_Func);
    ToolboxModule::Terminate();
}
