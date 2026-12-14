#include "HttpMasterClient.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <utility>

#include <cpr/status_codes.h>
#include <easylogging++.h>
#include <ncl_perf/profiler.h>

#include "service/matchmaking/master/HttpMasterResponse.h"

using namespace cpr;
using namespace taskcoro;
using namespace concurrencpp;

namespace
{
    constexpr size_t kMaxResponseBytes = 8 * 1024 * 1024;

#ifdef _WIN32
    // The Windows system proxy (e.g. set by v2rayN), or empty when disabled.
    // api.steampowered.com is often unreachable direct from CN networks, and
    // libcurl does not read the system proxy on its own.
    std::string ReadSystemProxy()
    {
        const char* key = "Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";

        DWORD enabled = 0;
        DWORD enabled_size = sizeof(enabled);
        if (RegGetValueA(HKEY_CURRENT_USER, key, "ProxyEnable", RRF_RT_REG_DWORD, nullptr, &enabled, &enabled_size) !=
                ERROR_SUCCESS ||
            enabled == 0)
        {
            return {};
        }

        char server[512] = {};
        DWORD server_size = sizeof(server);
        if (RegGetValueA(HKEY_CURRENT_USER, key, "ProxyServer", RRF_RT_REG_SZ, nullptr, server, &server_size) !=
            ERROR_SUCCESS)
        {
            return {};
        }

        std::string value(server);

        // Per-scheme form: "http=host:port;https=host:port"
        size_t https_pos = value.find("https=");
        if (https_pos != std::string::npos)
        {
            value = value.substr(https_pos + 6, value.find(';', https_pos) - https_pos - 6);
        }
        else if (value.find('=') != std::string::npos)
        {
            return {};
        }

        if (value.find("://") == std::string::npos)
        {
            value = "http://" + value;
        }

        return value;
    }
#endif
} // namespace

HttpMasterClient::HttpMasterClient(NextClientVersion client_version, std::string url) :
    url_(std::move(url))
{
    headers_.emplace("Content-type", "application/json");
    headers_.emplace("BuildVersion", BuildNextClientVersionString(client_version));
    // headers_["UID"] = user_info_->GetClientUid();
    // headers_["Branch"] = user_info_->GetUpdateBranch();
    // headers_["LaunchGameCount"] = std::to_string(user_info_->GetLaunchGameCount());
}

result<std::vector<MasterServerEntry>> HttpMasterClient::GetServerListAsync(
    std::function<void(const MasterServerEntry&)> entry_received_callback,
    std::shared_ptr<CancellationToken> cancellation_token
)
{
    Response response = co_await TaskCoro::RunIO([this, cancellation_token]
    {
        Header header;
        for (auto& [key, value] : headers_)
        {
            header.emplace(key, value);
        }

        Session session;
        session.SetUrl(url_);
        session.SetHeader(header);

#ifdef _WIN32
        std::string proxy = ReadSystemProxy();
        if (!proxy.empty())
        {
            LOG(INFO) << "[HttpMasterClient] Using system proxy " << proxy;
            session.SetProxies(Proxies{{"https", proxy}, {"http", proxy}});
        }
#endif
        LOG(INFO) << "[HttpMasterClient] Requesting server list";

        // The Steam Web API takes its parameters from the query string and
        // does not accept a request body on GET.
        if (url_.find("api.steampowered.com") == std::string::npos)
        {
            session.SetBody(Body("{\"method\": \"server_list\", \"data\": {\"extended\": true}}"));
        }
        session.SetConnectTimeout(kConnectTimeout);
        session.SetTimeout(kTimeout);
        session.SetProgressCallback(ProgressCallback([cancellation_token](cpr_pf_arg_t, cpr_pf_arg_t, cpr_pf_arg_t, cpr_pf_arg_t, intptr_t)
        {
            if (cancellation_token != nullptr && cancellation_token->IsCanceled())
            {
                return false;
            }

            return true;
        }));

        // the progress callback counts the bytes before content decoding, so the size limit is applied here
        std::string body;
        session.SetWriteCallback(WriteCallback([&body](std::string data, intptr_t)
        {
            body += data;

            return body.size() <= kMaxResponseBytes;
        }));

        Response response = session.Get();
        response.text = std::move(body);

        return response;
    });

    cancellation_token->ThrowIfCancelled();

    std::optional<std::vector<MasterServerEntry>> server_list = HttpMasterClient_ReadServerList(response);

    if (!server_list.has_value())
    {
        co_return std::vector<MasterServerEntry>{};
    }

    if (entry_received_callback)
    {
        for (const MasterServerEntry& entry : *server_list)
        {
            entry_received_callback(entry);
        }
    }

    co_return std::move(*server_list);
}

std::optional<std::vector<MasterServerEntry>> HttpMasterClient_ReadServerList(const Response& response)
{
    NCL_PROFILE_SCOPE();

    if (response.error.code != cpr::ErrorCode::OK)
    {
        LOG(WARNING) << "[HttpMasterClient] Server list request failed: " << response.error.message;
        return std::nullopt;
    }

    if (response.status_code != cpr::status::HTTP_OK)
    {
        LOG(WARNING) << "[HttpMasterClient] Server list request answered with HTTP status " << response.status_code;
        return std::nullopt;
    }

    LOG(INFO) << "[HttpMasterClient] Server list response: " << response.text.size() << " bytes";

    std::optional<std::vector<MasterServerEntry>> server_list = HttpMasterResponse_Parse(response.text);

    if (!server_list.has_value())
    {
        LOG(WARNING) << "[HttpMasterClient] Server list response is in no known layout";
        return std::nullopt;
    }

    LOG(INFO) << "[HttpMasterClient] Parsed " << server_list->size() << " servers";

    if (server_list->empty())
    {
        server_list->emplace_back();
    }

    return server_list;
}
