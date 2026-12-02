"""CPU build-option regressions; native build/link proofs are separate evidence."""

import shutil
import itertools
import json
import runpy
import subprocess
import sys
import tempfile
import types
import unittest
from unittest import mock
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
OPTIONS = ROOT / 'lcviewernoqt/cmake/RendererOptions.cmake'


class RendererBuildOptionsTests(unittest.TestCase):
    def configure_options(self, **options):
        cmake = shutil.which('cmake')
        self.assertIsNotNone(cmake, 'CMake is required for renderer build contracts')
        with tempfile.TemporaryDirectory(prefix='renderer-options-') as tmp:
            driver = Path(tmp) / 'options.cmake'
            driver.write_text(
                'include("' + OPTIONS.as_posix() + '")\n'
                'lc_renderer_option(WITH_PYTHONSCRIPT "Python scripting" ON)\n'
                'foreach(flag WITH_QT_UI WITH_LUACMDINTERFACE WITH_UNITTESTS WITH_PYTHONSCRIPT '
                'WITH_LEGACY_OPENGL_RENDERER WITH_RHI_RENDERER '
                'WITH_RENDERING_UNITTESTS WITH_RENDERER_TESTS)\n'
                '  message(STATUS "option:' + '${flag}=${${flag}}' + '")\n'
                'endforeach()\n', encoding='utf-8')
            return subprocess.run(
                [cmake, *['-D' + name + ':BOOL=' + value for name, value in options.items()],
                 '-P', str(driver)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, check=False, timeout=30)

    def succeeds(self, **options):
        result = self.configure_options(**options)
        self.assertEqual(0, result.returncode, result.stdout)
        return result.stdout

    def rejects(self, reason, **options):
        result = self.configure_options(**options)
        self.assertNotEqual(0, result.returncode, result.stdout)
        self.assertIn(reason, result.stdout)

    def test_default_keeps_legacy_and_legacy_tests(self):
        output = self.succeeds(WITH_QT_UI='ON', WITH_LUACMDINTERFACE='ON', WITH_UNITTESTS='ON')
        for flag, value in (('WITH_LEGACY_OPENGL_RENDERER', 'ON'), ('WITH_RHI_RENDERER', 'OFF'),
                            ('WITH_RENDERING_UNITTESTS', 'ON'), ('WITH_RENDERER_TESTS', 'OFF')):
            self.assertIn('option:' + flag + '=' + value, output)

    def test_tests_disabled_have_disabled_defaults(self):
        output = self.succeeds(WITH_UNITTESTS='OFF')
        self.assertIn('option:WITH_RENDERING_UNITTESTS=OFF', output)
        self.assertIn('option:WITH_RENDERER_TESTS=OFF', output)

    def test_cpu_only_defaults_do_not_request_graphics_tests(self):
        output = self.succeeds(WITH_LEGACY_OPENGL_RENDERER='OFF', WITH_UNITTESTS='ON',
                              WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='OFF')
        self.assertIn('option:WITH_RENDERING_UNITTESTS=OFF', output)

    def test_cairo_library_does_not_enable_a_gpu_host(self):
        self.succeeds(WITH_LEGACY_OPENGL_RENDERER='OFF', WITH_CAIRO='ON',
                      WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='OFF', WITH_UNITTESTS='ON')

    def test_unmigrated_hosts_require_legacy(self):
        for host in ('WITH_QT_UI', 'WITH_LUACMDINTERFACE'):
            with self.subTest(host=host):
                self.rejects('current UI/CLI hosts require', WITH_LEGACY_OPENGL_RENDERER='OFF',
                             **{host: 'ON'})

    def test_explicit_or_cached_legacy_tests_are_not_forced_off(self):
        self.rejects('WITH_RENDERING_UNITTESTS requires', WITH_LEGACY_OPENGL_RENDERER='OFF',
                     WITH_UNITTESTS='ON', WITH_RENDERING_UNITTESTS='ON')

    def test_legacy_tests_require_unit_tests(self):
        self.rejects('WITH_RENDERING_UNITTESTS requires', WITH_UNITTESTS='OFF',
                     WITH_RENDERING_UNITTESTS='ON')

    def test_legacy_dxf_comparison_requires_persistence(self):
        self.rejects('WITH_RENDERING_UNITTESTS requires WITH_PERSISTENCE',
            WITH_UNITTESTS='ON', WITH_RENDERING_UNITTESTS='ON', WITH_PERSISTENCE='OFF')

    def test_new_renderer_tests_are_not_legacy_tests(self):
        self.rejects('WITH_RENDERER_TESTS requires', WITH_RENDERER_TESTS='ON',
                     WITH_RHI_RENDERER='OFF', WITH_UNITTESTS='ON')

    def test_rhi_only_enables_separate_tests_without_legacy(self):
        output = self.succeeds(WITH_RHI_RENDERER='ON', WITH_LEGACY_OPENGL_RENDERER='OFF',
                              WITH_UNITTESTS='ON', WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='OFF')
        self.assertIn('option:WITH_RENDERER_TESTS=ON', output)
        self.assertIn('option:WITH_RENDERING_UNITTESTS=OFF', output)

    def test_rhi_tests_require_unit_tests(self):
        self.rejects('WITH_RENDERER_TESTS requires', WITH_RHI_RENDERER='ON',
                     WITH_RENDERER_TESTS='ON', WITH_UNITTESTS='OFF')

    def test_cpu_only_rejects_opengl_example_discovery(self):
        self.rejects('TINYSPLINE_BUILD_EXAMPLES requests OpenGL',
                     WITH_LEGACY_OPENGL_RENDERER='OFF', TINYSPLINE_BUILD_EXAMPLES='ON',
                     WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='OFF')

    def test_all_backend_combinations_keep_independent_test_defaults(self):
        for legacy, rhi in itertools.product(('ON', 'OFF'), repeat=2):
            with self.subTest(legacy=legacy, rhi=rhi):
                output = self.succeeds(WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='OFF',
                    WITH_UNITTESTS='ON', WITH_LEGACY_OPENGL_RENDERER=legacy, WITH_RHI_RENDERER=rhi)
                self.assertIn('option:WITH_RENDERING_UNITTESTS=' + legacy, output)
                self.assertIn('option:WITH_RENDERER_TESTS=' + rhi, output)

    def test_conan_cpu_defaults_are_applied_without_a_preset(self):
        output = self.succeeds(LC_CONAN_WITH_QT_UI='OFF', LC_CONAN_WITH_LUACMDINTERFACE='OFF',
            LC_CONAN_WITH_LEGACY_OPENGL_RENDERER='OFF', LC_CONAN_WITH_UNITTESTS='ON',
            LC_CONAN_WITH_PYTHONSCRIPT='OFF')
        for name in ('WITH_QT_UI', 'WITH_LUACMDINTERFACE', 'WITH_LEGACY_OPENGL_RENDERER', 'WITH_PYTHONSCRIPT'):
            self.assertIn('option:' + name + '=OFF', output)

    def test_every_conan_selection_rejects_a_cmake_override(self):
        defaults = {'WITH_QT_UI': 'OFF', 'WITH_LUACMDINTERFACE': 'OFF', 'WITH_UNITTESTS': 'ON',
            'WITH_PYTHONSCRIPT': 'OFF', 'WITH_LEGACY_OPENGL_RENDERER': 'ON', 'WITH_RHI_RENDERER': 'ON',
            'WITH_RENDERING_UNITTESTS': 'OFF', 'WITH_RENDERER_TESTS': 'ON'}
        flags = dict(defaults, **{'LC_CONAN_' + key: value for key, value in defaults.items()})
        self.succeeds(**flags)
        for name, value in defaults.items():
            with self.subTest(option=name):
                changed = dict(flags, **{name: 'OFF' if value == 'ON' else 'ON'})
                if value == 'OFF':
                    # Turned ON without Conan's dependencies: refused.
                    self.rejects("conflicts with Conan's dependency graph", **changed)
                else:
                    # Turned OFF: a subset of the resolved graph. Other option rules
                    # may still apply, but the Conan guard does not.
                    self.assertNotIn("conflicts with Conan's dependency graph",
                                     self.configure_options(**changed).stdout)

    def test_cached_conan_mismatch_requires_regeneration(self):
        with tempfile.TemporaryDirectory(prefix='renderer-cache-') as tmp:
            source = Path(tmp) / 'source'
            source.mkdir()
            (source / 'CMakeLists.txt').write_text(
                'cmake_minimum_required(VERSION 3.15)\nproject(CacheCheck NONE)\n'
                'include("' + OPTIONS.as_posix() + '")\n')
            command = ['cmake', '-S', str(source), '-B', str(Path(tmp) / 'build'),
                '-DWITH_QT_UI=OFF', '-DWITH_LUACMDINTERFACE=OFF', '-DWITH_UNITTESTS=OFF',
                '-DLC_CONAN_WITH_RHI_RENDERER=ON']
            result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, check=False, timeout=30)
            self.assertEqual(0, result.returncode, result.stdout)
            # The cache now holds WITH_RHI_RENDERER=ON; Conan no longer resolves it.
            result = subprocess.run([*command, '-DLC_CONAN_WITH_RHI_RENDERER=OFF'],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False, timeout=30)
            self.assertNotEqual(0, result.returncode)
            self.assertIn("conflicts with Conan's dependency graph", result.stdout)

    def test_provider_branch_does_not_replace_host_backend_or_test_options(self):
        root = (ROOT / 'CMakeLists.txt').read_text()
        branch = root.split('if(MSVC AND CMAKE_TOOLCHAIN_FILE AND', 1)[1].split('else()', 1)[0]
        self.assertNotRegex(branch, r'\bset\(WITH_')
        script = (ROOT / 'scripts/windows-install/buildLibrecadAndCreatePackage.bat').read_text()
        self.assertIn('-DWITH_LUACMDINTERFACE=OFF', script)

    def test_windows_root_license_is_installed_and_manifest_owned(self):
        # Master installs LICENSE with the other notices and NSIS shows it through
        # CPACK_RESOURCE_FILE_LICENSE; nothing copies it at configure time.
        root=(ROOT/'CMakeLists.txt').read_text()
        self.assertNotIn('file(COPY "${CMAKE_SOURCE_DIR}/LICENSE"',root)
        self.assertRegex(root,r'set\(_lc_source_license_files\s+LICENSE ')
        self.assertIn('set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")',root)

    def test_msvc_ui_source_parallelism_is_target_local_and_bounded(self):
        block=OPTIONS.read_text().split('function(lc_parallel_msvc_compile target)',1)[1].split('endfunction()',1)[0]
        self.assertIn('CMAKE_CXX_COMPILER_ID STREQUAL "MSVC"',block);self.assertIn('^Visual Studio',block)
        self.assertIn('target_compile_options(${target} PRIVATE /MP${_jobs})',block)
        self.assertIn('_jobs GREATER 4',block);self.assertIn('_jobs LESS 1',block);self.assertNotIn('CMAKE_CXX_FLAGS',block)
        cmake=(ROOT/'lcUI/CMakeLists.txt').read_text()
        self.assertIn('foreach(ui_objects lcui_objects lcui_bindings_objects lcui_widgets_objects)',cmake)
        self.assertIn('lc_parallel_msvc_compile(${ui_objects})',cmake)
        self.assertIn('lc_parallel_msvc_compile(lcunittest)',(ROOT/'unittest/CMakeLists.txt').read_text())

    def test_shared_ui_static_data_has_explicit_export_import_ownership(self):
        # The shared objects compile as lcui's own (exporting) side of lcui_api.h;
        # lcui's consumers see only its PUBLIC LC_UI_SHARED and import.
        header=(ROOT/'lcUI/lcui_api.h').read_text()
        self.assertIn('defined(lcui_EXPORTS)',header);self.assertIn('__declspec(dllexport)',header);self.assertIn('__declspec(dllimport)',header)
        cmake=(ROOT/'lcUI/CMakeLists.txt').read_text()
        self.assertIn('target_compile_definitions(${ui_objects} PRIVATE LC_UI_SHARED lcui_EXPORTS)',cmake)
        self.assertIn('target_compile_definitions(lcui PUBLIC LC_UI_SHARED)',cmake)
        for path,name in [('dialogs/addlayerdialog.h','AddLayerDialog'),('widgets/layermodel.h','LayerModel'),
                          ('widgets/linepatternpathpart.h','LinePatternPathPart'),('windowmanager.h','WindowManager')]:
            self.assertIn('class LC_UI_API '+name,(ROOT/'lcUI'/path).read_text())

    def test_ui_test_helpers_link_production_implementations_instead_of_recompiling_them(self):
        for path,form in [('dialogs/addlayerdialog.h','addlayerdialog'),
                          ('dialogs/addlinepatterndialog.h','addlinepatterndialog'),('widgets/layers.h','layers')]:
            source=(ROOT/'unittest/ui'/path).read_text()
            self.assertIn('#include <lcUI/'+path+'>',source)
            self.assertIn('#include <ui_'+form+'.h>',source)
            self.assertNotIn('.cpp>',source)

    def test_heavy_bindings_are_separate_without_duplicate_sources(self):
        cmake=(ROOT/'lcUI/CMakeLists.txt').read_text()
        self.assertIn('set(UI_BINDING_srcs\nlua/guibridge.cpp\nmanagers/copymanager.cpp\n)',cmake)
        sources=cmake.split('set(UI_srcs\n',1)[1].split('\n)',1)[0]
        sources='\n'.join(line for line in sources.splitlines() if not line.startswith('#'))
        body=cmake.split('# Phase 3 PR-3.2',1)[1].split(
            'if(WITH_PYTHONSCRIPT)',1)[1].split('endif()',1)[0]
        with tempfile.TemporaryDirectory(prefix='renderer-source-order-') as tmp:
            script=Path(tmp)/'order.cmake'
            script.write_text('set(UI_BINDING_srcs lua/guibridge.cpp managers/copymanager.cpp)\nset(UI_srcs\n'+sources+'\n)\n'+body+'\n'
                'if(NOT UI_BINDING_srcs STREQUAL "lua/guibridge.cpp;managers/copymanager.cpp;python/pyguibridge.cpp" OR\n'
                '   NOT UI_srcs MATCHES "^dialogs/textdialog.cpp;managers/uisettings.cpp;managers/contextmenumanager.cpp;python/pyeventhooks.cpp;'
                'python/pypluginloader.cpp;python/pyruntimesmoke.cpp;cadmdichild.cpp;")\n'
                '  message(FATAL_ERROR "Lost, duplicated or delayed UI sources: ${UI_srcs}")\nendif()\n'
                'set(unique ${UI_srcs})\nlist(REMOVE_DUPLICATES unique)\n'
                'if(NOT unique STREQUAL UI_srcs)\n message(FATAL_ERROR "Duplicated ordinary UI sources")\nendif()\n')
            result=subprocess.run(['cmake','-P',str(script)],capture_output=True,text=True,timeout=30)
            self.assertEqual(0,result.returncode,result.stdout+result.stderr)

    def test_cpu_factory_has_no_opengl_implementation(self):
        cpu = (ROOT / 'lcviewernoqt/painters/createpainter.cpp').read_text()
        legacy = (ROOT / 'lcviewernoqt/painters/opengl/createpainter.cpp').read_text()
        self.assertNotIn('opengl', cpu.lower())
        self.assertIn('createCairoImagePainter', cpu)
        self.assertIn('createOpenGLPainter', legacy)

    def test_generated_legacy_resource_directories_resolve_files(self):
        # Execute the actual CMake generation block, including normalization;
        # the pre-fix block loses both separators and cannot open either file.
        cmake=shutil.which('cmake');self.assertIsNotNone(cmake)
        text=(ROOT/'lcviewernoqt/CMakeLists.txt').read_text()
        start=text.index('    set(SHADER_PATH "${CMAKE_CURRENT_SOURCE_DIR}/painters/opengl/resources/shaders/")')
        end=text.index('    add_library(lcviewer_opengl',start)
        block=text[start:end]
        with tempfile.TemporaryDirectory(prefix='legacy-resources-') as tmp:
            root=Path(tmp);source=root/'source with spaces';build=root/'build with spaces';build.mkdir()
            resources=source/'painters/opengl/resources';shaders=resources/'shaders';fonts=resources/'fonts'
            shaders.mkdir(parents=True);fonts.mkdir()
            (shaders/'basic_shader.shader').write_bytes(b'shader')
            (fonts/'ABeeZee-Regular.otf').write_bytes(b'font')
            shutil.copyfile(ROOT/'lcviewernoqt/painters/opengl/resources/res.cpp.in',resources/'res.cpp.in')
            driver=root/'resources.cmake'
            def generate(fragment):
                driver.write_text('cmake_minimum_required(VERSION 3.28)\n'
                    'set(CMAKE_CURRENT_SOURCE_DIR "'+source.as_posix()+'")\n'
                    'set(CMAKE_CURRENT_BINARY_DIR "'+build.as_posix()+'")\n'+fragment,encoding='utf-8')
                result=subprocess.run([cmake,'-P',str(driver)],cwd=source,capture_output=True,text=True,timeout=30)
                self.assertEqual(0,result.returncode,result.stdout+result.stderr)
                generated=(build/'legacy-res.cpp').read_text()
                import re
                matches=dict(re.findall(r'const char\* (SHADER_PATH|FONT_PATH) = "([^"]*)";',generated))
                self.assertEqual({'SHADER_PATH','FONT_PATH'},set(matches))
                return matches
            paths=generate(block)
            self.assertEqual(b'shader',Path(paths['SHADER_PATH']+'basic_shader.shader').read_bytes())
            self.assertEqual(b'font',Path(paths['FONT_PATH']+'ABeeZee-Regular.otf').read_bytes())
            old=block.replace('    string(APPEND SHADER_PATH "/")\n','').replace('    string(APPEND FONT_PATH "/")\n','')
            self.assertNotEqual(block,old)
            previous=generate(old)
            self.assertFalse(Path(previous['SHADER_PATH']+'basic_shader.shader').exists())
            self.assertFalse(Path(previous['FONT_PATH']+'ABeeZee-Regular.otf').exists())

    def test_direct_legacy_consumers_link_native_apis_explicitly(self):
        for source in ('lcUI/CMakeLists.txt', 'luacmdinterface/CMakeLists.txt', 'unittest/CMakeLists.txt'):
            with self.subTest(source=source):
                text = (ROOT / source).read_text()
                self.assertIn('lcviewer_opengl', text)
                self.assertIn('OpenGL::GL', text)
                self.assertIn('GLEW::GLEW', text)

    def test_msvc_lua_target_configures_with_graphics_discovery_disabled(self):
        with tempfile.TemporaryDirectory(prefix='renderer-lua-no-graphics-') as tmp:
            root=Path(tmp)
            (root/'CMakeLists.txt').write_text(
                'cmake_minimum_required(VERSION 3.28)\nproject(LuaNoGraphics LANGUAGES CXX)\n'
                'set(MSVC TRUE)\nset(WITH_PERSISTENCE OFF)\nset(WITH_LEGACY_OPENGL_RENDERER OFF)\n'
                'set(CMAKE_DISABLE_FIND_PACKAGE_glew ON)\nset(CMAKE_DISABLE_FIND_PACKAGE_GLEW ON)\n'
                'set(CMAKE_INSTALL_BINDIR bin)\nset(CMAKE_INSTALL_LIBDIR lib)\n'
                'function(find_package name)\n'
                ' if(name STREQUAL "Eigen3")\n  add_library(Eigen3::Eigen INTERFACE IMPORTED)\n'
                ' elseif(NOT name STREQUAL "Lua" AND NOT name STREQUAL "Boost")\n  _find_package(${ARGV})\n endif()\nendfunction()\n'
                'function(collect_lib)\nendfunction()\nfunction(install_headers)\nendfunction()\n'
                'add_subdirectory("'+(ROOT/'lcadluascript').as_posix()+'" lua)\n'
                'get_target_property(links lcluascript LINK_LIBRARIES)\n'
                'if(links MATCHES "[Gg][Ll][Ee][Ww]" OR NOT "Eigen3::Eigen" IN_LIST links)\n'
                ' message(FATAL_ERROR "Wrong Lua-only dependencies: ${links}")\nendif()\n')
            result=subprocess.run(['cmake','-S',str(root),'-B',str(root/'build')],capture_output=True,text=True,timeout=30)
            self.assertEqual(0,result.returncode,result.stdout+result.stderr)

    def test_legacy_math_headers_are_an_explicit_target_dependency(self):
        text = (ROOT / 'lcviewernoqt/CMakeLists.txt').read_text().split('if(WITH_LEGACY_OPENGL_RENDERER)', 1)[1]
        self.assertIn('find_package(glm CONFIG REQUIRED)', text)
        self.assertIn('glm::glm', text)

    def test_python_runtime_process_checks_do_not_require_qt(self):
        text = (ROOT / 'unittest/python/python_runtime_test.cpp').read_text()
        self.assertNotRegex(text, r'#include\s*[<"]Q[A-Z]')
        self.assertIn('subprocess.run([executable,', text)
        self.assertIn('timeout=15', text)

    def test_python_dxf_case_is_conditional_not_the_other_callback_cases(self):
        text = (ROOT / 'unittest/scripting/customentitymanager_test.cpp').read_text()
        guarded = text.split('#if LC_USE_PERSISTENCE', 1)[1].split('#endif // LC_USE_PERSISTENCE', 1)[0]
        self.assertIn('TEST(CustomEntityDxfRoundTrip,', guarded)
        self.assertNotIn('TEST(ScriptCustomEntity,', guarded)
        self.assertNotIn('TEST(LuaCustomEntityManager,', guarded)
        self.assertIn('TEST(ScriptCustomEntityLuaRegistration,', text.split('#endif // LC_USE_PERSISTENCE', 1)[1])

    def test_macos_app_runtime_packaging_requires_the_app_target(self):
        text = (ROOT / 'CMakeLists.txt').read_text()
        self.assertIn('if(APPLE AND WITH_PYTHONSCRIPT AND TARGET librecad AND TARGET Python::Python)', text)

    def test_disabled_persistence_does_not_require_the_dxf_sdk(self):
        # libdxfrw is the vendored submodule, added only for persistence builds.
        root = (ROOT / 'CMakeLists.txt').read_text()
        block = root.split('if(WITH_PERSISTENCE)\n    set(LIBDXFRW_BUILD_DOC', 1)[1].split('\nendif()', 1)[0]
        self.assertIn('add_subdirectory("third_party/libdxfrw")', block)
        for name in ('CMakeLists.txt', 'unittest/CMakeLists.txt'):
            with self.subTest(source=name):
                self.assertNotIn('find_package(libdxfrw', (ROOT / name).read_text())

    def test_current_ui_requires_persistence_without_forcing_it_on(self):
        self.rejects('current Qt UI requires WITH_PERSISTENCE',
            WITH_QT_UI='ON', WITH_PERSISTENCE='OFF', WITH_RENDERING_UNITTESTS='OFF')
        self.succeeds(WITH_QT_UI='ON', WITH_PERSISTENCE='ON')
        self.succeeds(WITH_QT_UI='OFF', WITH_LUACMDINTERFACE='ON', WITH_PERSISTENCE='OFF',
            WITH_RENDERING_UNITTESTS='OFF')

    def test_required_options_module_is_visible_to_git(self):
        result = subprocess.run(['git', 'check-ignore', '--no-index', str(OPTIONS)], cwd=ROOT,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
        self.assertEqual(1, result.returncode, result.stdout + result.stderr)

    def test_build_metadata_is_generated_outside_the_source(self):
        with tempfile.TemporaryDirectory(prefix='renderer metadata space ') as tmp:
            source = Path(tmp) / 'source'
            source.mkdir()
            shutil.copy2(ROOT / 'lckernel/build_constants.cpp.in', source)
            output = Path(tmp) / 'build' / 'build_constants.cpp'
            result = subprocess.run(
                ['cmake', '-DDIR=' + str(source), '-DOUTPUT_FILE=' + str(output),
                 '-P', str(ROOT / 'lckernel/cmake/SetBuildInfo.cmake')],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
            self.assertEqual(0, result.returncode, result.stdout)
            self.assertTrue(output.is_file())
            self.assertIn('BUILD_INFO = "Release"', output.read_text())
            self.assertFalse((source / 'build_constants.cpp').exists())

    def test_build_metadata_rejects_missing_or_relative_output(self):
        for value in (None, 'relative.cpp'):
            with self.subTest(value=value), tempfile.TemporaryDirectory() as tmp:
                args = ['cmake', '-DDIR=' + str(ROOT / 'lckernel')]
                if value is not None:
                    args.append('-DOUTPUT_FILE=' + value)
                result = subprocess.run(
                    [*args, '-P', str(ROOT / 'lckernel/cmake/SetBuildInfo.cmake')], cwd=tmp,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
                self.assertNotEqual(0, result.returncode, result.stdout)
                self.assertIn('absolute build-tree OUTPUT_FILE', result.stdout)


class UiObjectBuildTests(unittest.TestCase):
    """Build the actual UI target declarations with small dependency fixtures.

    This checks CMake topology/usage requirements, not native Qt UI behavior.
    The full host build is separate evidence.
    """

    def test_ui_objects_are_shared_with_optional_tests_and_python(self):
        declarations = (ROOT / 'lcUI/CMakeLists.txt').read_text()
        declarations = 'set(UI_WIDGET_srcs ${UI_srcs})' + declarations.split(
            'set(UI_WIDGET_srcs ${UI_srcs})', 1)[1].split(
            'if(WITH_PYTHONSCRIPT AND WITH_PERSISTENCE)', 1)[0]
        for tests, python in itertools.product((False, True), repeat=2):
            with self.subTest(tests=tests, python=python), tempfile.TemporaryDirectory(
                    prefix='renderer-ui-objects-') as tmp:
                source = Path(tmp) / 'source'
                build = Path(tmp) / 'build'
                source.mkdir()
                (source / 'res').mkdir()
                (source / 'widgets').mkdir()
                (source / 'res/librecad.rc').write_text('')
                (source / 'main.cpp').write_text(
                    'int ui_value(); int binding_value(); int widget_value();\n'
                    'int main() { return ui_value() == 17 && binding_value() == 17 && widget_value() == 17 ? 0 : 1; }\n')
                shared_source=(
                    '#include <type_traits>\n'
                    '#ifndef UI_DEPENDENCY\n#error Missing compile usage requirement\n#endif\n'
                    '#if EXPECT_PYTHON\n'
                    '#ifndef LC_WITH_PYTHONSCRIPT\n#error Missing Python usage requirement\n#endif\n'
                    '#include "python-ready.h"\n'
                    '#elif defined(LC_WITH_PYTHONSCRIPT)\n#error Python leaked into OFF\n#endif\n'
                    'static_assert(std::is_same_v<int, int>, "C++17 dependency");\n'
                    'int FUNCTION() { return UI_DEPENDENCY; }\n')
                for path,function in [('ui.cpp','ui_value'),('binding.cpp','binding_value'),('widgets/widget.cpp','widget_value')]:
                    (source/path).write_text(('#include "widget-ready.h"\n' if function=='widget_value' else '')+
                        shared_source.replace('FUNCTION',function))
                (source / 'CMakeLists.txt').write_text(
                    'cmake_minimum_required(VERSION 3.15)\nproject(UiObjects LANGUAGES CXX)\n'
                    'function(lc_parallel_msvc_compile target)'+OPTIONS.read_text().split(
                        'function(lc_parallel_msvc_compile target)',1)[1].split('endfunction()',1)[0]+'endfunction()\n'
                    'set(CMAKE_CXX_STANDARD 14)\nset(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)\n'
                    'set(CMAKE_EXPORT_COMPILE_COMMANDS ON)\n'
                    'add_library(ui_dependencies INTERFACE)\n'
                    'target_compile_features(ui_dependencies INTERFACE cxx_std_17)\n'
                    'target_compile_definitions(ui_dependencies INTERFACE UI_DEPENDENCY=17)\n'
                    'target_include_directories(ui_dependencies INTERFACE "${CMAKE_BINARY_DIR}")\n'
                    'add_compile_definitions(EXPECT_PYTHON=$<BOOL:${WITH_PYTHONSCRIPT}>)\n'
                    'if(WITH_PYTHONSCRIPT)\n'
                    '  target_compile_definitions(ui_dependencies INTERFACE LC_WITH_PYTHONSCRIPT)\n'
                    '  add_custom_target(lcuipy_build_tree COMMAND "${CMAKE_COMMAND}" -E touch\n'
                    '      "${CMAKE_BINARY_DIR}/python-ready.h")\n'
                    'endif()\nset(UI_srcs main.cpp ui.cpp widgets/widget.cpp)\nset(UI_BINDING_srcs binding.cpp)\n'
                    'add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/widget-ready.h"\n'
                    ' COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_BINARY_DIR}/widget-ready.h")\n'
                    'set(UI_HEADERS "${CMAKE_BINARY_DIR}/widget-ready.h")\n'
                    'set(EXTRA_LIBS ui_dependencies)\n' + declarations +
                    'foreach(consumer lcui librecad lcui_bindings_objects lcui_widgets_objects)\n'
                    '  if(TARGET ${consumer})\n'
                    '    foreach(generator AUTOMOC AUTOUIC AUTORCC)\n'
                    '      get_target_property(value ${consumer} ${generator})\n'
                    '      if(NOT value STREQUAL "OFF")\n'
                    '        message(FATAL_ERROR "Redundant consumer ${generator}")\n'
                    '      endif()\n'
                    '    endforeach()\n'
                    '  endif()\n'
                    'endforeach()\n')
                query = build / '.cmake/api/v1/query'
                query.mkdir(parents=True)
                (query / 'codemodel-v2').touch()
                commands = [
                    ['cmake', '-S', str(source), '-B', str(build),
                     '-DWITH_UNITTESTS=' + ('ON' if tests else 'OFF'),
                     '-DWITH_PYTHONSCRIPT=' + ('ON' if python else 'OFF')],
                    ['cmake', '--build', str(build), '--parallel', '2'],
                ]
                for command in commands:
                    result = subprocess.run(command, stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT, text=True, timeout=60)
                    self.assertEqual(0, result.returncode, result.stdout)
                reply = build / '.cmake/api/v1/reply'
                index = json.loads(next(reply.glob('index-*.json')).read_text())
                model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
                targets = {item['name']: json.loads((reply / item['jsonFile']).read_text())
                           for item in model['configurations'][0]['targets']}
                self.assertEqual('OBJECT_LIBRARY', targets['lcui_objects']['type'])
                self.assertEqual('OBJECT_LIBRARY', targets['lcui_bindings_objects']['type'])
                self.assertEqual('OBJECT_LIBRARY', targets['lcui_widgets_objects']['type'])
                self.assertIn('lcui_objects', {dep['id'].split('::',1)[0] for dep in targets['lcui_widgets_objects']['dependencies']})
                self.assertEqual(tests, 'lcui' in targets)
                for name in ('librecad', 'lcui') if tests else ('librecad',):
                    target = targets[name]
                    self.assertNotIn(name + '_autogen', targets)
                    self.assertIn('lcui_objects', {dep['id'].split('::', 1)[0]
                                                for dep in target['dependencies']})
                    self.assertIn('lcui_bindings_objects', {dep['id'].split('::', 1)[0]
                                                for dep in target['dependencies']})
                    self.assertIn('lcui_widgets_objects', {dep['id'].split('::', 1)[0]
                                                for dep in target['dependencies']})
                    self.assertFalse(any(Path(item['path']).name in ('main.cpp', 'ui.cpp','binding.cpp','widget.cpp')
                                         for item in target.get('sources', [])))
                if (build / 'compile_commands.json').exists():
                    commands = json.loads((build / 'compile_commands.json').read_text())
                    self.assertEqual(4, len(commands))
                    self.assertEqual(2,sum('lcui_objects.dir' in item['command'] for item in commands))
                    self.assertEqual(1,sum('lcui_bindings_objects.dir' in item['command'] for item in commands))
                    self.assertEqual(1,sum('lcui_widgets_objects.dir' in item['command'] for item in commands))
                executable = build / ('librecad.exe' if sys.platform == 'win32' else 'librecad')
                if not executable.exists():
                    executable = build / 'Debug' / executable.name
                result = subprocess.run([str(executable)], stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT, text=True, timeout=15)
                self.assertEqual(0, result.returncode, result.stdout)


class ConanRendererRecipeTests(unittest.TestCase):
    """Exercise recipe logic without installing Conan or resolving dependencies."""
    @classmethod
    def setUpClass(cls):
        class InvalidConfiguration(Exception):
            pass
        class Toolchain:
            instances = []
            def __init__(self, recipe):
                self.variables = {}
                self.generated = False
                self.instances.append(self)
            def generate(self):
                self.generated = True
        modules = {name: types.ModuleType(name) for name in
            ('conan', 'conan.errors', 'conan.tools', 'conan.tools.cmake')}
        modules['conan'].ConanFile = object
        modules['conan.errors'].ConanInvalidConfiguration = InvalidConfiguration
        modules['conan.tools.cmake'].CMakeToolchain = Toolchain
        with mock.patch.dict(sys.modules, modules):
            cls.recipe_class = runpy.run_path(str(ROOT / 'conanfile.py'))['LibreCAD3']
        cls.invalid = InvalidConfiguration
        cls.toolchain = Toolchain

    def recipe(self, **options):
        recipe = self.recipe_class()
        recipe.options = types.SimpleNamespace(**dict(recipe.default_options, **options))
        recipe.dependencies_requested = []
        recipe.requires = recipe.dependencies_requested.append
        return recipe

    def requirements(self, **options):
        recipe = self.recipe(**options)
        recipe.validate()
        recipe.requirements()
        return {p.split('/')[0] for p in recipe.dependencies_requested}

    def test_windows_defaults_stay_legacy_without_unused_cli_dependencies(self):
        self.assertEqual({'boost', 'eigen', 'freetype', 'glew', 'glm', 'gtest', 'lua', 'rapidjson'},
            self.requirements())

    def test_cpu_and_rhi_have_no_legacy_dependency_requirements(self):
        for rhi in (False, True):
            with self.subTest(rhi=rhi):
                self.assertEqual({'boost', 'eigen', 'gtest', 'lua', 'rapidjson'}, self.requirements(
                    with_qt_ui=False, with_legacy_opengl_renderer=False, with_rhi_renderer=rhi,
                    with_renderer_tests=rhi))

    def test_cli_and_legacy_tests_select_glfw_independently(self):
        self.assertIn('libcurl', self.requirements(with_luacmdinterface=True))
        self.assertIn('glfw', self.requirements(with_luacmdinterface=True))
        self.assertIn('glfw', self.requirements(with_rendering_unittests=True))
        self.assertNotIn('libcurl', self.requirements(with_rendering_unittests=True))

    def test_disabled_unit_tests_do_not_require_gtest(self):
        self.assertNotIn('gtest', self.requirements(with_unittests=False))

    def test_test_dependency_and_windows_toolchain_match_the_project_standard(self):
        # GoogleTest disables cross-cppstd compatibility because it changes its ABI.
        recipe=self.recipe();recipe.requirements()
        self.assertIn('gtest/1.18.0',recipe.dependencies_requested)
        command=(ROOT/'scripts/windows-install/createConanDirAndInstallDependencies.bat').read_text()
        self.assertIn('set(CMAKE_CXX_STANDARD 17)',(ROOT/'CMakeLists.txt').read_text())
        self.assertIn('-s compiler.cppstd=17',command)
        self.assertNotIn('-s compiler.cppstd=14',command)

    def test_all_option_combinations_fail_closed(self):
        names = tuple(self.recipe_class.default_options)
        for values in itertools.product((False, True), repeat=len(names)):
            options = dict(zip(names, values))
            o = types.SimpleNamespace(**options)
            valid = ((not (o.with_qt_ui or o.with_luacmdinterface) or o.with_legacy_opengl_renderer)
                and (not o.with_rendering_unittests or (o.with_legacy_opengl_renderer and o.with_unittests))
                and (not o.with_renderer_tests or (o.with_rhi_renderer and o.with_unittests)))
            with self.subTest(options=options):
                if valid:
                    self.recipe(**options).validate()
                else:
                    with self.assertRaises(self.invalid):
                        self.recipe(**options).validate()

    def test_toolchain_records_every_boolean_without_duplicate_generation(self):
        options = dict(self.recipe_class.default_options, with_qt_ui=False,
            with_pythonscript=False, with_rhi_renderer=True, with_renderer_tests=True)
        recipe = self.recipe(**options)
        with tempfile.TemporaryDirectory(prefix='renderer-conan-') as tmp:
            package = Path(tmp) / 'package'
            (package / 'licenses').mkdir(parents=True)
            (package / 'licenses' / 'LICENSE').write_text('package license\n')
            recipe.generators_folder = str(Path(tmp) / 'generators')
            recipe.dependencies = types.SimpleNamespace(host={'zlib': types.SimpleNamespace(
                package_folder=str(package),
                ref=types.SimpleNamespace(name='zlib', version='1.3.1', revision='recipe-revision'),
                pref=types.SimpleNamespace(package_id='binary-id', revision='package-revision'))})
            recipe.generate()
        tc = self.toolchain.instances[-1]
        self.assertTrue(tc.generated)
        renderer = {key: value for key, value in tc.variables.items() if key.startswith('LC_CONAN_')}
        self.assertEqual({'LC_CONAN_' + key.upper(): value for key, value in options.items()}, renderer)
        self.assertTrue(all(type(value) is bool for value in renderer.values()))
        # The only other variable is the notice directory the same generate() stages.
        self.assertEqual({'LIBRECAD_DEPENDENCY_LICENSE_DIR'}, set(tc.variables) - set(renderer))
        self.assertNotIn('CMakeToolchain', recipe.generators)


if __name__ == '__main__':
    unittest.main()
