#include "HttpMasterClient.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

#include <algorithm>
#include <cstring>
#include <utility>

#include <cpr/status_codes.h>
#include <easylogging++.h>
#include <ncl_perf/profiler.h>

#include "service/geoip/GeoIpCountryDatabase.h"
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
    // WinHTTP with automatic proxy, the same path CS-OpenClient-CN uses:
    // it resolves and connects where libcurl direct times out on CN
    // networks, with no proxy program running.
    bool FetchWinHttp(const std::string& url, std::string& body, long& status)
    {
        const std::string prefix = "https://";
        if (!url.starts_with(prefix))
        {
            return false;
        }

        std::string rest = url.substr(prefix.size());
        size_t slash = rest.find('/');
        std::string host = rest.substr(0, slash);
        std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
        std::wstring wide_host(host.begin(), host.end());
        std::wstring wide_path(path.begin(), path.end());

        HINTERNET session = WinHttpOpen(
            L"NextClient", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == nullptr)
        {
            return false;
        }
        WinHttpSetTimeouts(session, 5000, 5000, 10000, 30000);

        HINTERNET connect = WinHttpConnect(session, wide_host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connect != nullptr
            ? WinHttpOpenRequest(
                  connect, L"GET", wide_path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                  WINHTTP_FLAG_SECURE)
            : nullptr;

        bool ok = request != nullptr &&
            WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr);

        if (ok)
        {
            DWORD status_code = 0;
            DWORD status_size = sizeof(status_code);
            WinHttpQueryHeaders(
                request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status_code, &status_size,
                nullptr);
            status = static_cast<long>(status_code);

            DWORD content_length = 0;
            DWORD length_size = sizeof(content_length);
            bool has_length = WinHttpQueryHeaders(
                request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &content_length,
                &length_size, nullptr);

            char buffer[16384];
            DWORD read = 0;
            bool read_ok = true;
            while (body.size() <= kMaxResponseBytes)
            {
                if (!WinHttpReadData(request, buffer, sizeof(buffer), &read))
                {
                    read_ok = false;
                    break;
                }
                if (read == 0)
                {
                    break;
                }
                body.append(buffer, read);
            }
            // A truncated body must fail so the caller retries instead of
            // feeding half a JSON document to the parser.
            ok = read_ok && body.size() <= kMaxResponseBytes &&
                (!has_length || body.size() >= content_length);
            if (!ok)
            {
                LOG(WARNING) << "[HttpMasterClient] WinHTTP body incomplete: " << body.size() << " of "
                             << content_length << " bytes";
            }
        }
        else
        {
            LOG(WARNING) << "[HttpMasterClient] WinHTTP request failed: " << GetLastError();
        }

        if (request != nullptr)
        {
            WinHttpCloseHandle(request);
        }
        if (connect != nullptr)
        {
            WinHttpCloseHandle(connect);
        }
        WinHttpCloseHandle(session);

        return ok;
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
#ifdef _WIN32
        if (url_.find("api.steampowered.com") != std::string::npos)
        {
            // Direct access is intermittent on CN networks; retry a few times.
            for (int attempt = 1; attempt <= 5; attempt++)
            {
                LOG(INFO) << "[HttpMasterClient] Requesting server list via WinHTTP, attempt " << attempt;
                Response winhttp_response;
                long status = 0;
                if (FetchWinHttp(url_, winhttp_response.text, status))
                {
                    winhttp_response.status_code = status;
                    return winhttp_response;
                }
            }
            Response winhttp_response;
            winhttp_response.error.code = cpr::ErrorCode::OPERATION_TIMEDOUT;
            winhttp_response.error.message = "WinHTTP request failed";
            return winhttp_response;
        }
#endif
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

    std::optional<std::vector<MasterServerEntry>> server_list;
    try
    {
        server_list = HttpMasterResponse_Parse(response.text);
    }
    catch (const std::exception& e)
    {
        LOG(WARNING) << "[HttpMasterClient] Server list parse failed: " << e.what();
        return std::nullopt;
    }

    if (!server_list.has_value())
    {
        LOG(WARNING) << "[HttpMasterClient] Server list response is in no known layout";
        return std::nullopt;
    }

    // Query CN servers first so low-latency local servers appear at the
    // start of the refresh instead of after the whole global list.
    {
        GeoIpCountryDatabase geoip;
        if (geoip.Open("platform/servers/geoip_country.mmdb") || geoip.Open("servers/geoip_country.mmdb"))
        {
            auto is_cn = [&geoip](const MasterServerEntry& entry)
            {
                GeoIpCountry country;
                return geoip.ResolveCountry(entry.address.GetIPHostByteOrder(), "en", country) &&
                    std::strcmp(country.code, "CN") == 0;
            };
            auto cn_end = std::stable_partition(server_list->begin(), server_list->end(), is_cn);
            LOG(INFO) << "[HttpMasterClient] CN servers first: " << (cn_end - server_list->begin());
        }
    }

    LOG(INFO) << "[HttpMasterClient] Parsed " << server_list->size() << " servers";

    if (server_list->empty())
    {
        server_list->emplace_back();
    }

    return server_list;
}
