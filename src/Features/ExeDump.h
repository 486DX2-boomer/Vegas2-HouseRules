// Debug: writes the decrypted game exe next to it ([Debug] DumpExe=1), for reverse engineering.
// The in-memory image is written as a PE file Ghidra can load: raw layout == virtual layout.
#pragma once
#include "../Core/Log.h"
#include "../Core/Platform.h"

class ExeDump
{
public:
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
};
