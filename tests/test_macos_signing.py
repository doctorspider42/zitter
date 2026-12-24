from datetime import datetime
from pathlib import Path
import plistlib
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import macos_signing as signing


class SigningTests(unittest.TestCase):
    def test_every_hardlink_path_is_signed_independently(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / 'Zitter.app'
            binary = app / 'Contents/MacOS/Chromium'
            binary.parent.mkdir(parents=True)
            binary.write_bytes(b'\xcf\xfa\xed\xfe' + b'app')
            (app / 'Contents/Info.plist').write_bytes(plistlib.dumps({'CFBundleExecutable': 'Chromium'}))
            library = binary.parent / 'libexample.dylib'
            library.write_bytes(b'\xcf\xfa\xed\xfe' + b'library')
            alias = app / 'Contents/Frameworks/libexample.dylib'
            alias.parent.mkdir()
            signing.os.link(library, alias)
            with mock.patch.object(signing.subprocess, 'run') as run:
                signing.sign_bundle(app, 'test')
            signed_paths = [c.args[0][-1] for c in run.call_args_list if '--sign' in c.args[0]]
            self.assertEqual({str(library), str(alias), str(app)}, set(signed_paths))

    def test_signing_identity_is_pinned_and_never_falls_back_to_adhoc(self):
        with tempfile.TemporaryDirectory() as directory:
            config = Path(directory) / 'signing.json'
            with mock.patch.object(signing, 'SIGNING_CONFIG', config), mock.patch.dict(
                    signing.os.environ, {}, clear=True):
                with self.assertRaisesRegex(ValueError, 'permanent certificate'):
                    signing.signing_identity()
                config.write_text('{"identity": "saved-certificate"}')
                self.assertEqual('saved-certificate', signing.signing_identity())
                self.assertEqual('explicit-certificate', signing.signing_identity('explicit-certificate'))
                with self.assertRaises(ValueError):
                    signing.signing_identity('-')

    def test_nested_code_is_signed_before_its_parent_and_verified_strictly(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / 'Zitter.app'
            helper = app / 'Contents/Frameworks/Helper.app'
            for bundle, name in ((app, 'Chromium'), (helper, 'Helper')):
                binary = bundle / 'Contents/MacOS' / name
                binary.parent.mkdir(parents=True)
                binary.write_bytes(b'\xcf\xfa\xed\xfe' + b'code')
                with (bundle / 'Contents/Info.plist').open('wb') as stream:
                    plistlib.dump({'CFBundleExecutable': name}, stream)
            library = app / 'Contents/Frameworks/libexample.dylib'
            library.write_bytes(b'\xcf\xfa\xed\xfe' + b'library')
            with mock.patch.object(signing.subprocess, 'run') as run:
                signing.sign_bundle(app, 'permanent-certificate')
            calls = [call.args[0] for call in run.call_args_list]
            self.assertEqual([str(library), str(helper), str(app)], [cmd[-1] for cmd in calls[:-1]])
            self.assertIn('--identifier', calls[-2])
            self.assertIn('dev.zitter.browser', calls[-2])
            self.assertIn('--strict', calls[-1])
            self.assertIn('--deep', calls[-1])
            for command in calls[:-1]:
                self.assertNotIn('--deep', command)

    def profile(self, **changes):
        profile = {
            'TeamIdentifier': ['TEAM'], 'ProvisionsAllDevices': True,
            'ExpirationDate': datetime(2040, 1, 1),
            'Entitlements': {'com.apple.application-identifier': 'TEAM.dev.zitter.browser',
                             'keychain-access-groups': ['TEAM.*']}}
        return profile | changes

    def test_passkey_entitlements_stay_within_the_profile(self):
        now = datetime(2027, 1, 1)
        granted = signing.passkey_entitlements(self.profile(), 'dev.zitter.browser', now)
        self.assertEqual({'com.apple.application-identifier': 'TEAM.dev.zitter.browser',
                          'com.apple.developer.team-identifier': 'TEAM',
                          'keychain-access-groups': ['TEAM.dev.zitter.browser.webauthn']}, granted)
        icloud = self.profile()
        icloud['Entitlements'][signing.ICLOUD_PASSKEYS] = True
        self.assertIs(True, signing.passkey_entitlements(
            icloud, 'dev.zitter.browser', now)[signing.ICLOUD_PASSKEYS])
        for wrong in (self.profile(ProvisionsAllDevices=False),
                      self.profile(ExpirationDate=datetime(2026, 1, 1)),
                      self.profile(Entitlements={'com.apple.application-identifier': 'TEAM.other'}),
                      self.profile(Entitlements={
                          'com.apple.application-identifier': 'TEAM.dev.zitter.browser'})):
            with self.assertRaises(ValueError):
                signing.passkey_entitlements(wrong, 'dev.zitter.browser', now)

    def test_profile_is_embedded_and_only_the_browser_claims_its_entitlements(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / 'Zitter.app'
            helper = app / 'Contents/Frameworks/Helper.app'
            for bundle in (app, helper):
                binary = bundle / 'Contents/MacOS/Main'
                binary.parent.mkdir(parents=True)
                binary.write_bytes(b'\xcf\xfa\xed\xfe' + b'code')
                (bundle / 'Contents/Info.plist').write_bytes(
                    plistlib.dumps({'CFBundleExecutable': 'Main'}))
            profile = Path(directory) / 'zitter.provisionprofile'
            profile.write_bytes(b'profile')
            embedded = app / 'Contents/embedded.provisionprofile'
            signed = {}

            def run(command, **_):
                if '--sign' in command:
                    entitlements = (plistlib.loads(Path(command[command.index('--entitlements') + 1])
                                                   .read_bytes())
                                    if '--entitlements' in command else {})
                    signed[Path(command[-1]).name] = (entitlements, embedded.is_file())

            with mock.patch.object(signing, 'read_profile', return_value=self.profile()), \
                    mock.patch.object(signing.subprocess, 'run', side_effect=run):
                signing.sign_bundle(app, 'certificate', hardened_runtime=True, profile=profile)
                entitlements, was_embedded = signed['Zitter.app']
                self.assertTrue(was_embedded)
                self.assertEqual(['TEAM.dev.zitter.browser.webauthn'],
                                 entitlements['keychain-access-groups'])
                self.assertIn('com.apple.security.device.camera', entitlements)
                self.assertNotIn('keychain-access-groups', signed['Helper.app'][0])
                # Signing again without a profile must not leave the old one behind.
                signing.sign_bundle(app, 'certificate', hardened_runtime=True)
                self.assertFalse(embedded.exists())
                self.assertNotIn('keychain-access-groups', signed['Zitter.app'][0])


if __name__ == '__main__':
    unittest.main()
