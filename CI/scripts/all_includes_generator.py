import json
import fnmatch
import os

from pathlib import Path
from glob import glob
from time import perf_counter
from typing import List

import sparcle_utils, codegen_context, logger_utils


def load_config(config_path):
    with open(config_path, 'r', encoding='utf-8') as f:
        return json.load(f)


def match_patterns(path, patterns):
    path_str = str(path).replace(os.sep, '/')
    return any(fnmatch.fnmatch(path_str, pattern) for pattern in patterns)


TARGET_TOKENS = ("SR_CLASS", "SR_STRUCT", "SR_ENUM", "@script")

def collect_files(logger: logger_utils.Logger, context: codegen_context.CodegenContext):
    start = perf_counter()

    config_path = Path(context.config_dir) / 'codegen-mask.json'
    config = load_config(config_path)

    includes = config.get('scripts-include' if context.is_script else 'engine-include', [])
    excludes = config.get('scripts-exclude' if context.is_script else 'engine-exclude', [])

    includes = tuple(sparcle_utils.normalize_path(p) for p in includes)
    excludes = tuple(sparcle_utils.normalize_path(p) for p in excludes)

    end = perf_counter()
    logger.log_info(f'Loading config "{config_path}" time: {end - start:.2f} sec')
    logger.log_info(f'Analyze dir: {context.analyze_dir}')

    tokens = TARGET_TOKENS
    files_for_codegen = []

    analyze_dir = sparcle_utils.normalize_path(context.analyze_dir)

    # от порядка обхода зависит порядок AllIncludes.cxx и регистрации классов
    prune_by_includes = not context.is_script and len(includes) > 0 and all('/' in inc for inc in includes)

    try:
        for dir_path, dir_names, files in os.walk(analyze_dir):
            dir_prefix = sparcle_utils.normalize_path(dir_path) + '/'

            kept_dir_names = []
            for dir_name in dir_names:
                child_path = dir_prefix + dir_name + '/'
                if any(ex in child_path for ex in excludes):
                    continue
                if prune_by_includes:
                    relative_child_path = child_path[len(analyze_dir) + 1:]
                    if not any(inc in child_path or inc.startswith(relative_child_path) for inc in includes):
                        continue
                kept_dir_names.append(dir_name)
            dir_names[:] = kept_dir_names

            for name in files:
                file_path = sparcle_utils.normalize_path(os.path.join(dir_path, name))

                if any(ex in file_path for ex in excludes):
                    continue

                if not any(inc in file_path for inc in includes):
                    continue

                # читаем файл одним куском (намного быстрее)
                with open(file_path, 'r', encoding='utf-8', errors='ignore') as f:
                    text = f.read()

                if any(token in text for token in tokens):
                    files_for_codegen.append(file_path)

    except Exception as e:
        logger.log_fatal_error(f'Error during file collection: {e}')
        return []

    return files_for_codegen


def get_engine_include_args(context: codegen_context.CodegenContext):
    engine_root = ''
    if context.is_script:
        engine_root = context.help_sources_dir
    else:
        engine_root = context.analyze_dir + '/Engine'

    includes = [
        f'{engine_root}/inc',
        f'{engine_root}/libs/Utils/inc',
        f'{engine_root}/libs/ImmediateGUI/inc',
        f'{engine_root}/libs/Scripting/inc',
        f'{engine_root}/libs/Audio/inc',
        f'{engine_root}/libs/Physics/inc',
        f'{engine_root}/libs/Navigation/inc',
        f'{engine_root}/libs/Graphics/inc',
    ]

    include_args = [f'-I{ sparcle_utils.normalize_path(os.path.abspath(inc))}' for inc in includes]
    return include_args


def generate_all_includes_cxx(logger: logger_utils.Logger, context: codegen_context.CodegenContext) -> str:
    logger.log_info(f'Repo path: {os.path.abspath(context.analyze_dir)}')
    logger.log_info('Collect all files...')

    start = perf_counter()
    context.files_for_codegen = collect_files(logger, context)
    end = perf_counter()
    logger.log_info(f'Collecting files time: {end - start:.2f} sec')

    logger.log_info(f'Collected files: {len(context.files_for_codegen)}')

    cached_file = os.path.abspath(sparcle_utils.normalize_path(f'{context.codegen_dir}/AllIncludes.cxx'))

    # Получаем директорию из пути к файлу
    directory = os.path.dirname(cached_file)

    if not os.path.exists(directory):
        os.makedirs(directory)

    with open(f'{cached_file}', 'w', encoding='utf8') as f:
        f.write(sparcle_utils.codegen_cpp_header_comment)

        f.write('#define SR_ENGINE_CODEGEN_CLANG_PARSE_MODE\n\n')
        f.write('#define SR_ENGINE_COMMON_PCH_FOR_BASE_CODE\n\n')

        for file in context.files_for_codegen:
            f.write(f'#include "{os.path.abspath(file)}"' + '\n')

    return cached_file