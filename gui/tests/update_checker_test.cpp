#include "update_checker.hpp"

int main()
{
    if (!isNewerVersion("v1.0.4", "1.0.3")) return 1;
    if (!isNewerVersion("v1.1.0", "1.0.99")) return 2;
    if (isNewerVersion("v1.0.3", "1.0.3")) return 3;
    if (isNewerVersion("v1.0.2", "1.0.3")) return 4;
    if (isNewerVersion("v1.0.4-rc1", "1.0.3")) return 5;
    if (isNewerVersion("unknown", "1.0.3")) return 6;
    const auto release = parseLatestRelease(R"({"tag_name": "v1.0.4", "body": "Update"})");
    if (!release || release->version != "v1.0.4") return 7;
    if (release->url != "https://github.com/WiiListZ/dwc-server-advanced-patcher/releases/tag/v1.0.4") return 8;
    if (parseLatestRelease(R"({"tag_name": "not-a-version"})")) return 9;
    if (parseLatestRelease(R"({"message": "Not Found"})")) return 10;
    // The notes are unescaped, and fields of nested objects are not mistaken
    // for those of the release.
    const auto notes = parseLatestRelease(R"({"author": {"tag_name": "v9.9.9", "body": "no", "list": [1, {"a": "]}"}]},
        "draft": false, "id": 12, "assets": [], "published_at": "2026-10-06T17:01:54Z", "tag_name": "v1.0.7",
        "body": "# New\r\n- \"quoted\" \u2192 \ud83d\ude00 \\ done"})");
    if (!notes || notes->version != "v1.0.7") return 11;
    if (notes->notes != "# New\r\n- \"quoted\" \xe2\x86\x92 \xf0\x9f\x98\x80 \\ done") return 12;
    if (notes->date != "6 October 2026") return 13;
    if (release->notes != "Update" || !release->date.empty()) return 14;
    for (const char* broken : {"", "{", "[]", "{\"tag_name\"", "{\"tag_name\": \"v1.0.7", "{\"tag_name\": \"v1.0.7\", \"body\": \"\\u12\"}",
                               "{\"body\": [[[", "<html>"}) {
        if (parseLatestRelease(broken)) return 15;
    }
    if (parseLatestRelease(R"({"tag_name": "v1.0.7/../../x"})")) return 16;
    return 0;
}
