"""Import FEZ 1.12 from your own local PC installation for FEZ³DS."""
import argparse
from pathlib import Path
import sys

from data_pack import DESTINATION, NAMES, install, verify
from fez_content import Content, installed
from support import program


def convert(game, folder, progress, extra_language=None):
    from prepare_room import make_scene
    from audio import build
    progress("Reading FEZ content packs...")
    content = Content(game, audio=True)
    if not content.volumes:
        progress("SoundLevels.sdl absent. Using default sound levels.")
    make_scene(content, folder, progress, extra_language)
    progress("Encoding sound effects and music...")
    build(content, folder)


def run(game, folder, progress, extra_language=None):
    if game is None:
        progress("Verifying imported data...")
        size = verify(folder)
    else:
        game = game.expanduser().absolute()
        if game.is_dir():
            installed(game)
        elif not game.is_file():
            raise ValueError(f"Game path not found: {game}")
        for tool in ("bsdtar", "ffmpeg"):
            program(tool)
        if extra_language is not None:
            extra_language = extra_language.expanduser().absolute()
            if extra_language.is_dir():
                installed(extra_language)
            elif not extra_language.is_file():
                raise ValueError(f"Second game path not found: {extra_language}")
        size = install(folder, lambda target, report: convert(game, target, report, extra_language), progress)
    return f"Verified {len(NAMES)} files ({size / 2**20:.1f} MiB) in\n{folder.absolute()}"


def failure(exc):
    if isinstance(exc, (ValueError, OSError)):
        return str(exc)
    if isinstance(exc, KeyError):
        return f"Missing FEZ resource or glyph: {exc}. Use a complete FEZ 1.12 installation."
    return f"Conversion failed ({type(exc).__name__}): {exc}. Check your game version and tools."


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, nargs="?", help="FEZ installation or Content folder")
    parser.add_argument("--extra-language", type=Path, metavar="GAME",
                        help="also read text and fonts from a second English or Russian FEZ installation")
    parser.add_argument("--verify", action="store_true", help="check the existing data without writing")
    parser.add_argument("--gui", action="store_true", help="choose folders in a window")
    dest = parser.add_mutually_exclusive_group()
    dest.add_argument("--sd", type=Path, help="SD root or Azahar sdmc directory (default: ./sdmc)")
    dest.add_argument("--output", type=Path, help="exact data directory for development")
    args = parser.parse_args(argv)
    if args.gui or (not args.game and not args.verify):
        if args.game or args.sd or args.output or args.verify or args.extra_language:
            parser.error("Use --gui alone, or supply a game folder or --verify with a destination.")
        try:
            from import_window import choose
            return choose(run, failure)
        except (ImportError, RuntimeError) as err:
            print(f"Window unavailable: {err}\nUse the command line with a game folder and --sd.", file=sys.stderr)
            return 1
    if args.verify and (args.game or args.extra_language):
        parser.error("--verify needs only the destination, without a game path")
    if args.sd is not None and not args.sd.expanduser().is_dir():
        parser.error("The --sd directory must exist. Choose the root of your SD card.")
    target = args.output.expanduser() if args.output else (args.sd or Path("sdmc")).expanduser() / DESTINATION
    try:
        print(run(args.game, target, lambda message: print(message, flush=True), args.extra_language))
    except KeyboardInterrupt:
        print("Import cancelled.", file=sys.stderr)
        return 130
    except Exception as exc:
        print("FEZ3DS:", failure(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
