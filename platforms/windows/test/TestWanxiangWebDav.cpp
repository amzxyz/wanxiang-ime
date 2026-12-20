// SPDX-License-Identifier: GPL-3.0-only
#include <WanxiangWebDavPlan.h>
#include <cassert>

using namespace weasel::webdav;

int main() {
  const LocalVersion original{"same", 900}, newer{"changed", 950};
  const RemoteVersion remote{L"\"1\"", L"", 128, 1000};
  const RemoteVersion updated{L"\"2\"", L"", 150, 1100};
  const SyncRecord record{"same", remote};

  // EVO rewrites the snapshot mtime even when the vocabulary is unchanged.
  assert(ChooseTransfer(&original, &remote, &record).transfer ==
         Transfer::None);
  const LocalVersion rewritten{"same", 1100};
  assert(ChooseTransfer(&rewritten, &remote, &record).transfer ==
         Transfer::None);
  assert(ChooseTransfer(&newer, &remote, &record).transfer == Transfer::Upload);
  assert(ChooseTransfer(&original, &updated, &record).transfer ==
         Transfer::Download);
  assert(ChooseTransfer(&original, nullptr, &record).transfer ==
         Transfer::Upload);
  assert(ChooseTransfer(nullptr, &remote, &record).transfer ==
         Transfer::Download);
  const auto conflict = ChooseTransfer(&newer, &updated, &record);
  assert(conflict.transfer == Transfer::Download && conflict.conflict);
  const LocalVersion latest{"changed", 1200};
  const auto first = ChooseTransfer(&latest, &remote, nullptr);
  assert(first.transfer == Transfer::Upload && first.conflict);
  auto no_tag = remote;
  no_tag.etag.clear();
  const SyncRecord no_tag_record{"same", no_tag};
  ++no_tag.size;
  assert(ChooseTransfer(&original, &no_tag, &no_tag_record).transfer ==
         Transfer::Download);

  assert(StrongEtag(L"\"1\""));
  assert(!StrongEtag(L"W/\"1\""));
  assert(!StrongEtag(L"\"1\r\n2\""));
  assert(SnapshotName(L"wanxiang.userdb.tsv"));
  assert(!SnapshotName(L"wanxiang.pending.userdb.tsv"));
  assert(!SnapshotName(L".interrupted.userdb.tsv"));
  assert(!SnapshotName(L"installation.yaml"));
  assert(SnapshotHeader("#@/db_type\tuserdb\r\n#@/record_count\t2\r\n#\r\n"));
  assert(!SnapshotHeader("<html>login required</html>"));
  assert(!SnapshotHeader("#@/db_type\tuserdb\n#@/record_count\t2"));
  assert(!SnapshotHeader("#@/db_type\tother\n#@/record_count\t2\n"));

  const auto root =
      DecodePath("/dav/%E4%B8%87%E8%B1%A1%E6%8B%BC%E9%9F%B3/rime-sync/");
  assert(root && root->size() == 3);
  assert(EncodeSegment(u8"万象拼音 +") ==
         "%E4%B8%87%E8%B1%A1%E6%8B%BC%E9%9F%B3%20%2B");
  const auto device = RelativePath(
      *root,
      "https://dav.example/dav/%e4%b8%87%e8%b1%a1%e6%8b%bc%e9%9f%b3/rime-sync/"
      "Pixel+8/wanxiang.userdb.tsv");
  assert(device && *device == (std::vector<std::string>{
                                  "Pixel+8", "wanxiang.userdb.tsv"}));
  assert(!RelativePath(*root, "/dav/wrong/rime-sync/Pixel"));
  assert(!DecodePath("/a/%2e%2e/x"));
  assert(!DecodePath("/a/%2fetc"));
  assert(!DecodePath("/a/%5cfile"));
  assert(!DecodePath("/a/%00file"));
  assert(!DecodePath("/a/%GG"));
  assert(!DecodePath("/a//b"));
}
