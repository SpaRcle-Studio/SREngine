import json
import fnmatch
import os
import re
import shutil

from pathlib import Path
from glob import glob
from time import perf_counter

import sparcle_utils, codegen_context, logger_utils


def load_config(config_path):
    with open(config_path, 'r', encoding='utf-8') as f:
        return json.load(f)


def match_patterns(path, patterns):
    path_str = str(path).replace(os.sep, '/')
    return any(fnmatch.fnmatch(path_str, pattern) for pattern in patterns)


def glob_to_regex(pattern):
    """Преобразует glob-шаблон в регулярное выражение."""
    pattern = pattern.replace('\\', '/')
    if not any(ch in pattern for ch in '*?['):
        if pattern.endswith('/'):
            # папка — экранируем
            pattern = re.escape(pattern.rstrip('/')) + r'(/|$)'
        else:
            # файл — экранируем
            pattern = re.escape(pattern)
        return re.compile(f'^{pattern}')
    else:
        # шаблон — преобразуем
        return re.compile(fnmatch_translate(pattern))


def fnmatch_translate(pat):
    """Аналог fnmatch.translate, но всегда с ^ и $"""
    import fnmatch
    return '^' + fnmatch.translate(pat).rstrip('$\n') + '$'


def collect_files(logger: logger_utils.Logger, context: codegen_context.CodegenContext):
    logger.log_info(f'Collecting source files in \"{context.analyze_dir}\"...')

    start = perf_counter()

    config_path = Path(context.config_dir) / 'PackSourcesConfig.json'
    config = load_config(config_path)

    logger.log_info(f'Loaded config from \"{config_path}\": {config}')

    includes = [glob_to_regex(sparcle_utils.normalize_path(os.path.join(context.analyze_dir, p.lstrip('/')))) for p in config.get('include', [])]
    excludes = [glob_to_regex(sparcle_utils.normalize_path(os.path.join(context.analyze_dir, p.lstrip('/')))) for p in config.get('exclude', [])]

    include_regex = re.compile("|".join(r.pattern for r in includes))
    exclude_regex = re.compile("|".join(r.pattern for r in excludes))

    include_prefixes = []
    for p in config.get('include', []):
        full_pattern = sparcle_utils.normalize_path(os.path.join(context.analyze_dir, p.lstrip('/')))
        wildcard_indices = [full_pattern.find(ch) for ch in '*?[' if ch in full_pattern]
        include_prefixes.append(full_pattern[:min(wildcard_indices)] if wildcard_indices else full_pattern)

    collected_files = []

    for dir_path, dir_names, files in os.walk(context.analyze_dir):
        dir_prefix = sparcle_utils.normalize_path(dir_path) + '/'
        dir_names[:] = [
            dir_name for dir_name in dir_names
            if any((dir_prefix + dir_name + '/').startswith(prefix) or prefix.startswith(dir_prefix + dir_name + '/') for prefix in include_prefixes)
        ]

        for name in files:
            file_path = sparcle_utils.normalize_path(os.path.join(dir_path, name))

            if exclude_regex.search(file_path):
                continue

            if include_regex.search(file_path):
                collected_files.append([file_path, False])

    for dir_path, _, files in os.walk(context.build_dir + '/Codegen'):
        for name in files:
            file_path = sparcle_utils.normalize_path(os.path.join(dir_path, name))
            collected_files.append([file_path, True])

    end = perf_counter()
    logger.log_info(f'Collecting {len(collected_files)} files time: {end - start:.2f} sec')

    return collected_files

def copy_files(logger: logger_utils.Logger, context: codegen_context.CodegenContext):
    collected_files = collect_files(logger, context)

    api_folder = context.analyze_dir + '/Resources/API'

    start = perf_counter()

    logger.log_info(f'Copying engine API to \"{api_folder}\"...')

    target_paths = set()
    copied = 0
    created_dirs = set()

    for file_path, in_build_folder in collected_files:
        file_path = Path(file_path)

        if in_build_folder:
            relative_path = file_path.relative_to(context.build_dir)
        else:
            relative_path = file_path.relative_to(context.analyze_dir)

        target_path = Path(api_folder) / relative_path
        target_paths.add(sparcle_utils.normalize_path(str(target_path)))

        with open(file_path, 'rb') as src_file:
            data = src_file.read()

        if target_path.is_file():
            with open(target_path, 'rb') as dst_file:
                if dst_file.read() == data:
                    continue

        if target_path.parent not in created_dirs:
            target_path.parent.mkdir(parents=True, exist_ok=True)
            created_dirs.add(target_path.parent)

        with open(target_path, 'wb') as dst_file:
            dst_file.write(data)
        copied += 1

    removed = 0
    if os.path.isdir(api_folder):
        for dir_path, _, files in os.walk(api_folder, topdown=False):
            for name in files:
                file_path = sparcle_utils.normalize_path(os.path.join(dir_path, name))
                if file_path not in target_paths:
                    os.remove(file_path)
                    removed += 1
            if not os.listdir(dir_path):
                os.rmdir(dir_path)

    end = perf_counter()
    logger.log_info(f'Copying engine API time: {end - start:.2f} sec, copied: {copied}, removed: {removed}')
