// SPDX-License-Identifier: GPL-2.0-or-later
#include "credential_store.hpp"

#include <libsecret/secret.h>

#include <mutex>

namespace blufox::secrets {

namespace {

const SecretSchema *schema()
{
	static const SecretSchema s = {"com.blufox-studio.LiveOBS",
				       SECRET_SCHEMA_NONE,
				       {
					       {"service", SECRET_SCHEMA_ATTRIBUTE_STRING},
					       {"account", SECRET_SCHEMA_ATTRIBUTE_STRING},
					       {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
				       },
				       0,
				       nullptr,
				       nullptr,
				       nullptr,
				       nullptr,
				       nullptr,
				       nullptr,
				       nullptr};
	return &s;
}

std::mutex g_cancelMutex;
GCancellable *g_cancel = nullptr;

GCancellable *cancellable()
{
	std::lock_guard<std::mutex> lock(g_cancelMutex);
	if (!g_cancel)
		g_cancel = g_cancellable_new();
	return G_CANCELLABLE(g_object_ref(g_cancel));
}

} // namespace

void cancelPending()
{
	std::lock_guard<std::mutex> lock(g_cancelMutex);
	if (g_cancel)
		g_cancellable_cancel(g_cancel);
}

void resetCancel()
{
	std::lock_guard<std::mutex> lock(g_cancelMutex);
	if (g_cancel)
		g_object_unref(g_cancel);
	g_cancel = g_cancellable_new();
}

bool store(const std::string &account, const std::string &secret)
{
	GError *error = nullptr;
	const std::string label = std::string(kService) + ": " + account;
	GCancellable *cancel = cancellable();
	const gboolean ok = secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, label.c_str(),
						       secret.c_str(), cancel, &error, "service", kService, "account",
						       account.c_str(), nullptr);
	g_object_unref(cancel);
	if (error)
		g_error_free(error);
	return ok == TRUE;
}

std::optional<std::string> load(const std::string &account)
{
	GError *error = nullptr;
	GCancellable *cancel = cancellable();
	gchar *value = secret_password_lookup_sync(schema(), cancel, &error, "service", kService, "account",
						   account.c_str(), nullptr);
	g_object_unref(cancel);
	if (error)
		g_error_free(error);
	if (!value)
		return std::nullopt;
	std::string out(value);
	secret_password_free(value);
	return out;
}

bool remove(const std::string &account)
{
	GError *error = nullptr;
	GCancellable *cancel = cancellable();
	secret_password_clear_sync(schema(), cancel, &error, "service", kService, "account", account.c_str(), nullptr);
	g_object_unref(cancel);
	const bool ok = error == nullptr;
	if (error)
		g_error_free(error);
	return ok;
}

bool available()
{
	GError *error = nullptr;
	GCancellable *cancel = cancellable();
	SecretService *service = secret_service_get_sync(SECRET_SERVICE_NONE, cancel, &error);
	g_object_unref(cancel);
	if (error)
		g_error_free(error);
	if (!service)
		return false;
	g_object_unref(service);
	return true;
}

} // namespace blufox::secrets
