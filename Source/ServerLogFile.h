#pragma once

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>

// Game text and character names arrive in the S6 server's CP936 encoding.
// A pre-upgrade file may continue receiving rows until it is migrated offline.
inline FILE* OpenServerLog(const char* path, bool& utf8)
{
	static const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
	FILE* file = fopen(path, "a+t");
	if (!file) return NULL;

	unsigned char header[sizeof(bom)] = {};
	if (fseek(file, 0, SEEK_SET) == 0)
	{
		size_t read = fread(header, 1, sizeof(header), file);
		if (!ferror(file) && fseek(file, 0, SEEK_END) == 0)
		{
			utf8 = read == sizeof(bom) && memcmp(header, bom, sizeof(bom)) == 0;
			if (ftell(file) != 0) return file;
			utf8 = true;
			if (fwrite(bom, 1, sizeof(bom), file) == sizeof(bom) && fflush(file) == 0)
				return file;
		}
	}
	fclose(file);
	return NULL;
}

inline void WriteServerLogText(FILE* file, bool utf8, const char* text)
{
	if (!file || !text) return;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
	while (*p && *p < 0x80) ++p;
	if (!utf8 || !*p)
	{
		fputs(text, file);
		return;
	}

	int size = static_cast<int>(strlen(text));
	int count = MultiByteToWideChar(936, 0, text, size, NULL, 0);
	if (!count) return;
	std::wstring wide(count, L'\0');
	if (!MultiByteToWideChar(936, 0, text, size, &wide[0], count)) return;
	int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, NULL, 0, NULL, NULL);
	if (!bytes) return;
	std::string encoded(bytes, '\0');
	if (WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, &encoded[0], bytes, NULL, NULL))
		fwrite(encoded.data(), 1, bytes, file);
}

inline void WriteServerLogLine(FILE* file, bool utf8, const char* text)
{
	if (!file) return;
	WriteServerLogText(file, utf8, text);
	fputc('\n', file);
}
