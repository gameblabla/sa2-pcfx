"""A save directory holding a fresh profile, so tests start at the title.

A console without one asks for a language and a name first. tests/profile.srm
is what the game wrote after those two screens.
"""
from pathlib import Path
from shutil import copy
import sys


def seed(directory):
    sram = Path(directory)/'sram'
    sram.mkdir(parents=True, exist_ok=True)
    copy(Path(__file__).with_name('profile.srm'), sram/'sa2fx.cue.srm')
    return directory


if __name__ == '__main__':
    seed(sys.argv[1])
