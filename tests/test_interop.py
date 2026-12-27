"""C ABI and COM object smoke tests. No shell registration or user files are changed."""
import ctypes
import json
from pathlib import Path
import sys
import unittest
import uuid

DIRECTORY = Path(sys.argv.pop(1)).resolve()


class Buffer(ctypes.Structure):
    _fields_ = [('data', ctypes.c_void_p), ('size', ctypes.c_size_t)]


class Interop(unittest.TestCase):
    def profile_request(self, request, expected=0):
        library = ctypes.CDLL(str(DIRECTORY / 'ASNO.Core.dll'))
        library.asno_profile_v1.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(Buffer)]
        library.asno_release_buffer_v1.argtypes = [ctypes.POINTER(Buffer)]
        source = json.dumps(request, ensure_ascii=False).encode('utf-8')
        result = Buffer()
        self.assertEqual(library.asno_profile_v1(source, len(source), ctypes.byref(result)), expected)
        try:
            return json.loads(ctypes.string_at(result.data, result.size))
        finally:
            library.asno_release_buffer_v1(ctypes.byref(result))

    def test_profile_api_preserves_noop_and_exposes_effective_order(self):
        original = self.profile_request({'operation': 'describe'})
        configured = self.profile_request({'operation': 'configure', 'profile': original['profile'], 'options': original['options']})
        self.assertEqual(configured['profile'], original['profile'])
        self.assertEqual(configured['resolved_rules'], original['resolved_rules'])
        self.assertIsInstance(configured['diagnostics'], list)

    def test_profile_api_validates_supported_presets_without_mutation(self):
        presets = self.profile_request({'operation': 'presets'})['profiles']
        self.assertEqual(len(presets), 5)
        for profile in presets:
            with self.subTest(profile=profile['id']):
                self.assertEqual(self.profile_request({'operation': 'validate', 'profile': profile})['profile'], profile)

    def test_profile_api_rejects_unknown_fields_and_unsafe_options(self):
        self.assertIn('error', self.profile_request({'operation': 'describe', 'command': 'run'}, expected=1))
        profile = self.profile_request({'operation': 'describe'})['profile']
        profile['execution']['permanent_delete'] = True
        self.assertIn('error', self.profile_request({'operation': 'validate', 'profile': profile}, expected=1))

    def test_pure_transform_abi(self):
        library = ctypes.CDLL(str(DIRECTORY / 'ASNO.Core.dll'))
        library.asno_transform_v1.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t,
                                              ctypes.POINTER(Buffer)]
        library.asno_release_buffer_v1.argtypes = [ctypes.POINTER(Buffer)]
        source = json.dumps([{'name': 'AÇÃO - Final!!.PDF', 'directory': False}], ensure_ascii=False).encode('utf-8')
        result = Buffer()
        self.assertEqual(library.asno_api_version(), 1)
        self.assertEqual(library.asno_transform_v1(source, len(source), None, 0, ctypes.byref(result)), 0)
        try:
            document = json.loads(ctypes.string_at(result.data, result.size))
            self.assertEqual(document['items'][0]['name'], 'acao-final.pdf')
        finally:
            library.asno_release_buffer_v1(ctypes.byref(result))
        self.assertFalse(result.data)

    def test_pure_transform_returns_error_without_cpp_exception(self):
        library = ctypes.CDLL(str(DIRECTORY / 'ASNO.Core.dll'))
        library.asno_transform_v1.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t,
                                              ctypes.POINTER(Buffer)]
        library.asno_release_buffer_v1.argtypes = [ctypes.POINTER(Buffer)]
        result = Buffer()
        self.assertEqual(library.asno_transform_v1(b'{bad', 4, None, 0, ctypes.byref(result)), 1)
        self.assertIn('error', json.loads(ctypes.string_at(result.data, result.size)))
        library.asno_release_buffer_v1(ctypes.byref(result))

    def test_shell_com_factory_and_explorer_command(self):
        ole = ctypes.OleDLL('ole32')
        ole.CoInitializeEx(None, 2)
        shell = ctypes.WinDLL(str(DIRECTORY / 'ASNO.Shell.dll'))
        class GUID(ctypes.Structure):
            _fields_ = [('bytes', ctypes.c_ubyte * 16)]
        def guid(text):
            return GUID((ctypes.c_ubyte * 16).from_buffer_copy(uuid.UUID(text).bytes_le))
        def method(pointer, index, result_type, *args):
            table = ctypes.cast(pointer, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
            return ctypes.WINFUNCTYPE(result_type, ctypes.c_void_p, *args)(table[index])
        factory = ctypes.c_void_p()
        clsid = guid('8D8B99B7-E86F-4C2D-97E4-912FD75D6806')
        iid_factory = guid('00000001-0000-0000-C000-000000000046')
        shell.DllGetClassObject.argtypes = [ctypes.POINTER(GUID), ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_void_p)]
        self.assertEqual(shell.DllGetClassObject(ctypes.byref(clsid), ctypes.byref(iid_factory), ctypes.byref(factory)), 0)
        command = ctypes.c_void_p()
        iid_command = guid('A08CE4D0-FA25-44AB-B57C-C7B1C323E0B9')
        create = method(factory, 3, ctypes.c_long, ctypes.c_void_p, ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_void_p))
        self.assertEqual(create(factory, None, ctypes.byref(iid_command), ctypes.byref(command)), 0)
        title = ctypes.c_void_p()
        get_title = method(command, 3, ctypes.c_long, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p))
        self.assertEqual(get_title(command, None, ctypes.byref(title)), 0)
        self.assertEqual('Asno - Sanitize Names Only', ctypes.wstring_at(title))
        ole.CoTaskMemFree.argtypes = [ctypes.c_void_p]
        ole.CoTaskMemFree(title)
        icon = ctypes.c_void_p()
        get_icon = method(command, 4, ctypes.c_long, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p))
        self.assertEqual(get_icon(command, None, ctypes.byref(icon)), 0)
        resource = ctypes.wstring_at(icon)
        self.assertTrue(resource.endswith('ASNO.Shell.dll,-101'))
        ole.CoTaskMemFree(icon)
        small_icon = ctypes.c_void_p()
        shell_api = ctypes.WinDLL('shell32')
        shell_api.ExtractIconExW.argtypes = [ctypes.c_wchar_p, ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p), ctypes.c_uint]
        self.assertEqual(shell_api.ExtractIconExW(resource.rsplit(',', 1)[0], -101, None, ctypes.byref(small_icon), 1), 1)
        self.assertTrue(small_icon.value)
        user = ctypes.WinDLL('user32')
        user.DestroyIcon.argtypes = [ctypes.c_void_p]
        self.assertTrue(user.DestroyIcon(small_icon))
        # Exercise the classic menu with a real Shell IDataObject for an artificial file.
        fixture = Path(__file__).resolve().parents[1] / 'build/interop-menu-fixtures' / str(uuid.uuid4())
        fixture.mkdir(parents=True)
        sample = fixture / 'TEST.txt'
        sample.write_text('Artificial context menu fixture.', encoding='utf-8')
        pidl = ctypes.c_void_p()
        shell_api.SHParseDisplayName.argtypes = [ctypes.c_wchar_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p), ctypes.c_ulong, ctypes.c_void_p]
        self.assertEqual(shell_api.SHParseDisplayName(str(sample), None, ctypes.byref(pidl), 0, None), 0)
        data_object = ctypes.c_void_p()
        folder_pidl = ctypes.c_void_p()
        self.assertEqual(shell_api.SHParseDisplayName(str(fixture), None, ctypes.byref(folder_pidl), 0, None), 0)
        iid_data = guid('0000010E-0000-0000-C000-000000000046')
        shell_api.SHCreateDataObject.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p), ctypes.c_void_p, ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_void_p)]
        shell_api.ILFindLastID.argtypes = [ctypes.c_void_p]
        shell_api.ILFindLastID.restype = ctypes.c_void_p
        children = (ctypes.c_void_p * 1)(shell_api.ILFindLastID(pidl))
        self.assertEqual(shell_api.SHCreateDataObject(folder_pidl, 1, children, None, ctypes.byref(iid_data), ctypes.byref(data_object)), 0)
        initializer = ctypes.c_void_p()
        iid_init = guid('000214E8-0000-0000-C000-000000000046')
        query = method(command, 0, ctypes.c_long, ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_void_p))
        self.assertEqual(query(command, ctypes.byref(iid_init), ctypes.byref(initializer)), 0)
        self.assertEqual(method(initializer, 3, ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p)(initializer, None, data_object, None), 0)
        context = ctypes.c_void_p()
        iid_context = guid('000214E4-0000-0000-C000-000000000046')
        self.assertEqual(query(command, ctypes.byref(iid_context), ctypes.byref(context)), 0)
        user.CreatePopupMenu.restype = ctypes.c_void_p
        menu = user.CreatePopupMenu()
        self.assertTrue(menu)
        query_menu = method(context, 3, ctypes.c_long, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)
        self.assertGreater(query_menu(context, menu, 0, 100, 200, 0), 0)
        caption = ctypes.create_unicode_buffer(256)
        user.GetMenuStringW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_wchar_p, ctypes.c_int, ctypes.c_uint]
        self.assertGreater(user.GetMenuStringW(menu, 0, caption, 256, 0x400), 0)
        self.assertEqual(caption.value, 'Asno - Sanitize Names Only')
        class MenuItemInfo(ctypes.Structure):
            _fields_ = [('cbSize', ctypes.c_uint), ('fMask', ctypes.c_uint), ('fType', ctypes.c_uint),
                        ('fState', ctypes.c_uint), ('wID', ctypes.c_uint), ('hSubMenu', ctypes.c_void_p),
                        ('hbmpChecked', ctypes.c_void_p), ('hbmpUnchecked', ctypes.c_void_p), ('dwItemData', ctypes.c_size_t),
                        ('dwTypeData', ctypes.c_wchar_p), ('cch', ctypes.c_uint), ('hbmpItem', ctypes.c_void_p)]
        item = MenuItemInfo()
        item.cbSize = ctypes.sizeof(item)
        item.fMask = 0x80 | 0x04  # MIIM_BITMAP | MIIM_SUBMENU
        user.GetMenuItemInfoW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_bool, ctypes.POINTER(MenuItemInfo)]
        self.assertTrue(user.GetMenuItemInfoW(menu, 0, True, ctypes.byref(item)))
        self.assertTrue(item.hbmpItem)
        self.assertTrue(item.hSubMenu)
        user.DestroyMenu.argtypes = [ctypes.c_void_p]
        self.assertTrue(user.DestroyMenu(menu))
        method(context, 2, ctypes.c_ulong)(context)
        method(initializer, 2, ctypes.c_ulong)(initializer)
        method(data_object, 2, ctypes.c_ulong)(data_object)
        ole.CoTaskMemFree(pidl)
        ole.CoTaskMemFree(folder_pidl)
        enumerator = ctypes.c_void_p()
        enumerate_commands = method(command, 10, ctypes.c_long, ctypes.POINTER(ctypes.c_void_p))
        self.assertEqual(enumerate_commands(command, ctypes.byref(enumerator)), 0)
        child = ctypes.c_void_p()
        fetched = ctypes.c_ulong()
        next_command = method(enumerator, 3, ctypes.c_long, ctypes.c_ulong, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_ulong))
        self.assertEqual(next_command(enumerator, 1, ctypes.byref(child), ctypes.byref(fetched)), 0)
        self.assertEqual(fetched.value, 1)
        self.assertEqual(get_title(child, None, ctypes.byref(title)), 0)
        self.assertIn(ctypes.wstring_at(title), ('Escolher perfil…', 'Choose profile…'))
        ole.CoTaskMemFree(title)
        method(child, 2, ctypes.c_ulong)(child)
        method(enumerator, 2, ctypes.c_ulong)(enumerator)
        method(command, 2, ctypes.c_ulong)(command)
        method(factory, 2, ctypes.c_ulong)(factory)
        self.assertEqual(shell.DllCanUnloadNow(), 0)
        ole.CoUninitialize()


if __name__ == '__main__':
    unittest.main(verbosity=2)
