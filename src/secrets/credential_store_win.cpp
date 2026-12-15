// SPDX-License-Identifier: GPL-2.0-or-later
#include "credential_store.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincred.h>

#include <vector>

namespace blufox::secrets {

namespace {

std::wstring widen(const std::string &s)
{
	if (s.empty())
		return {};
	const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring out(static_cast<size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
	return out;
}

std::wstring targetName(const std::string &account)
{
	return widen(std::string(kService) + "/" + account);
}

} // namespace

bool store(const std::string &account, const std::string &secret)
{
	std::wstring target = targetName(account);
	std::wstring user = widen(account);
	std::vector<BYTE> blob(secret.begin(), secret.end());

	CREDENTIALW cred = {};
	cred.Type = CRED_TYPE_GENERIC;
	cred.TargetName = target.data();
	cred.UserName = user.data();
	cred.CredentialBlobSize = static_cast<DWORD>(blob.size());
	cred.CredentialBlob = blob.empty() ? nullptr : blob.data();
	cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
	const bool ok = CredWriteW(&cred, 0) == TRUE;
	SecureZeroMemory(blob.data(), blob.size());
	return ok;
}

std::optional<std::string> load(const std::string &account)
{
	const std::wstring target = targetName(account);
	PCREDENTIALW cred = nullptr;
	if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred))
		return std::nullopt;
	std::string value(reinterpret_cast<const char *>(cred->CredentialBlob), cred->CredentialBlobSize);
	SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
	CredFree(cred);
	return value;
}

bool remove(const std::string &account)
{
	const std::wstring target = targetName(account);
	if (CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0))
		return true;
	return GetLastError() == ERROR_NOT_FOUND;
}

bool available()
{
	return true;
}

void cancelPending() {}

void resetCancel() {}

} // namespace blufox::secrets
