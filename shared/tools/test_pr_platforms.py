import re
import unittest

import yaml

from pr_platforms import BUILDS, WORKFLOWS, platforms


class PrPlatformTest(unittest.TestCase):
    def test_platform_builds_are_called_once_on_the_merge_result(self):
        review = yaml.load((WORKFLOWS / "pr-checks.yml").read_text(), Loader=yaml.BaseLoader)
        trigger = review["on"]["pull_request"]
        self.assertEqual(trigger["branches"], ["dev"])
        self.assertNotIn("paths", trigger)
        self.assertEqual(set(trigger["types"]), {"opened", "synchronize", "reopened", "edited", "labeled"})
        self.assertEqual(set(review["jobs"]["scope"]["outputs"]), set(BUILDS))
        self.assertEqual(review["permissions"], {"contents": "read"})
        for platform, filename in BUILDS.items():
            with self.subTest(platform=platform):
                job = review["jobs"][platform]
                self.assertEqual(job["uses"], f"./.github/workflows/{filename}")
                self.assertEqual(job["with"]["source_sha"], "${{ github.sha }}")
                self.assertNotIn("secrets", job)
                self.assertEqual(job["if"], f"needs.scope.outputs.{platform} == 'true'")
                build = yaml.load((WORKFLOWS / filename).read_text(), Loader=yaml.BaseLoader)
                self.assertIn("workflow_call", build["on"])
                self.assertNotIn("pull_request", build["on"])
                self.assertIn("push", build["on"])
                self.assertIn("workflow_dispatch", build["on"])

    def test_platform_only_and_combined_changes(self):
        for platform, filename in BUILDS.items():
            self.assertEqual(platforms([f"platforms/{platform}/src/test/file"]), {platform})
            self.assertEqual(platforms([f".github/workflows/{filename}"]), {platform})
        self.assertEqual(platforms(["platforms/android/app/X.kt", "platforms/windows/X.cpp"]),
                         {"android", "windows"})
        self.assertEqual(platforms([".github/workflows/android-release.yml"]), {"android"})

    def test_desktop_dependencies(self):
        desktop = {"linux", "macos"}
        self.assertEqual(platforms(["shared/desktop/schedule.cpp"]), desktop | {"windows"})
        self.assertEqual(platforms(["shared/tools/desktop_scheme.py"]), desktop)
        self.assertEqual(platforms(["shared/desktop/backspace.h"]), desktop | {"windows"})
        self.assertEqual(platforms(["shared/brand/settings-palette.h"]), {"windows", "macos"})
        self.assertEqual(platforms(["platforms/windows/resource/settings-icons/save.svg"]), {"windows", "macos"})
        # A header stored in the Windows tree may also be compiled by both other desktops.
        for source in (WORKFLOWS.parents[1] / "shared/desktop").glob("*.cpp"):
            for header in re.findall(r'^#include "(Wanxiang[^"]+)"', source.read_text(), re.M):
                self.assertEqual(platforms([f"platforms/windows/include/{header}"]), desktop | {"windows"}, header)

    def test_all_platforms(self):
        for path in ("shared/manifests/wanxiang-scheme.json", "shared/brand/wanxiang.svg",
                     "shared/tools/bundle-wanxiang-scheme.py", "shared/common/new.h",
                     ".github/workflows/release.yml", ".github/workflows/pr-checks.yml", "version.txt"):
            self.assertEqual(platforms([path]), set(BUILDS), path)

    def test_docs_and_large_pr(self):
        docs = [f"platforms/android/docs/{i}.md" for i in range(305)]
        self.assertFalse(platforms(docs + ["platforms/macos/README.mdx"]))
        self.assertEqual(platforms(docs + ["platforms/linux/输入面板.cpp"]), {"linux"})
