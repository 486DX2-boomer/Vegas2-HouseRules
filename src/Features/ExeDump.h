// Debug: writes the decrypted game exe next to it ([ExeDump]), for reverse engineering.
// The in-memory image is written as a PE file Ghidra can load: raw layout == virtual layout.
// A one-shot at game start, so changing the setting needs a restart.
#pragma once
#include "../Core/Feature.h"
#include "../Core/Log.h"

class ExeDump final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        v.Section("ExeDump", "Debug: for reverse engineering only. Read at game start.");
        v.Bool("Enabled", m_enabled, false, "Write the decrypted game exe to R6Vegas2_Game.exe.dump.");
    }

    bool Install(const ModuleText&) override
    {
        if (m_enabled)
            Write();
        return true;
    }

private:
    static void Write()
    {
        uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);
        auto dos = (IMAGE_DOS_HEADER*)base;
        auto nt  = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
        DWORD size = nt->OptionalHeader.SizeOfImage;

        uint8_t* copy = (uint8_t*)VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE);
        if (!copy)
            return;
        for (DWORD off = 0; off < size; off += 0x1000)
        {
            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQuery(base + off, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
                !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
                memcpy(copy + off, base + off, 0x1000);
        }
        auto cnt = (IMAGE_NT_HEADERS*)(copy + dos->e_lfanew);
        auto sec = IMAGE_FIRST_SECTION(cnt);
        for (int i = 0; i < cnt->FileHeader.NumberOfSections; i++, sec++)
        {
            sec->PointerToRawData = sec->VirtualAddress;
            sec->SizeOfRawData    = sec->Misc.VirtualSize;
        }

        char path[MAX_PATH];
        GetModuleFileNameA(nullptr, path, MAX_PATH);
        strcat_s(path, ".dump");
        FILE* f = nullptr;
        if (fopen_s(&f, path, "wb") == 0 && f)
        {
            fwrite(copy, 1, size, f);
            fclose(f);
            Log("dumped decrypted image to %s (%u bytes)", path, size);
        }
        VirtualFree(copy, 0, MEM_RELEASE);
    }

    bool m_enabled = false;
};
