// SPDX-License-Identifier: GPL-2.0-or-later
#include "credential_store.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace blufox::secrets {

namespace {

struct CFRelease_ {
	void operator()(CFTypeRef ref) const
	{
		if (ref)
			CFRelease(ref);
	}
};

CFStringRef cfString(const std::string &s)
{
	return CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(s.data()),
				       static_cast<CFIndex>(s.size()), kCFStringEncodingUTF8, false);
}

CFMutableDictionaryRef baseQuery(const std::string &account)
{
	CFMutableDictionaryRef q = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
							     &kCFTypeDictionaryValueCallBacks);
	CFStringRef service = cfString(kService);
	CFStringRef acc = cfString(account);
	CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
	CFDictionarySetValue(q, kSecAttrService, service);
	CFDictionarySetValue(q, kSecAttrAccount, acc);
	CFRelease(service);
	CFRelease(acc);
	return q;
}

} // namespace

bool store(const std::string &account, const std::string &secret)
{
	CFDataRef data = CFDataCreate(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(secret.data()),
				      static_cast<CFIndex>(secret.size()));

	CFMutableDictionaryRef query = baseQuery(account);
	CFMutableDictionaryRef update = CFDictionaryCreateMutable(
		kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFDictionarySetValue(update, kSecValueData, data);
	OSStatus status = SecItemUpdate(query, update);
	CFRelease(update);

	if (status == errSecItemNotFound) {
		CFDictionarySetValue(query, kSecValueData, data);
		CFDictionarySetValue(query, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
		status = SecItemAdd(query, nullptr);
	}
	CFRelease(query);
	CFRelease(data);
	return status == errSecSuccess;
}

std::optional<std::string> load(const std::string &account)
{
	CFMutableDictionaryRef query = baseQuery(account);
	CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
	CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
	CFTypeRef result = nullptr;
	const OSStatus status = SecItemCopyMatching(query, &result);
	CFRelease(query);
	if (status != errSecSuccess || !result)
		return std::nullopt;
	CFDataRef data = static_cast<CFDataRef>(result);
	std::string value(reinterpret_cast<const char *>(CFDataGetBytePtr(data)),
			  static_cast<size_t>(CFDataGetLength(data)));
	CFRelease(result);
	return value;
}

bool remove(const std::string &account)
{
	CFMutableDictionaryRef query = baseQuery(account);
	const OSStatus status = SecItemDelete(query);
	CFRelease(query);
	return status == errSecSuccess || status == errSecItemNotFound;
}

bool available()
{
	return true;
}

void cancelPending() {}

void resetCancel() {}

} // namespace blufox::secrets
