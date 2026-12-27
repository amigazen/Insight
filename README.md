# Insight

After meditation comes... Insight

Insight is a comprehensive Guru Meditation error checker and analyzer for Amiga systems. It provides detailed explanations and troubleshooting guidance for system errors, helping developers and users understand and resolve system crashes.

## About Insight

Insight automatically detects and analyzes Guru Meditation errors from the Amiga system. When launched from Workbench, it automatically checks the system's LastAlert array for any recent errors and displays them in a user-friendly dialog.

### Key Features

- **Automatic Error Detection** - Checks system LastAlert array for recent errors
- **Comprehensive Error Database** - 200+ predefined error codes with detailed explanations
- **User-Friendly Interface** - Reaction-based requester.class GUI with clear error dialogs
- **Command-Line Support** - Manual error code analysis and testing
- **Guru Mode** - Become a _guru_ by studying random errors from the database
- **Resident Mode** - Remembers task names across a reset, so the crashed program can be named afterwards
- **Alert Requester** - Optionally shows alerts and CPU exceptions in a requester, as they happen
- **Stacktrace** - Shows where the program failed when SegTracker is running, down to the source line

## Operating Modes

### Workbench Mode (Automatic)
When you double-click the Insight icon in Workbench, the application automatically:
- Checks the system's LastAlert array for recent errors
- Displays any reason found for the last session to Alert, in a requester
- Provides detailed insight on the possible causes of the Alert
- Exits after showing the error information, or silently if nothing to show

### Command Line Mode (Manual)
You can also run Insight from the command line with various options:

```bash
# Basic Usage
Insight [ERROR/K=code] [GURU/S] [RESIDENT/S] [ALERTPATCH/S] [RELEASEJOURNAL/S]

# Parameters
ERROR=0xXXXXXXXX  # Analyze a specific error code
GURU              # Show a random error
RESIDENT          # Start the resident, or stop it if it is already running
ALERTPATCH        # With RESIDENT: show alerts in a requester
RELEASEJOURNAL    # Free the memory Insight keeps across a reset

# Examples
Insight ERROR=0x80000004
Insight GURU
Insight RESIDENT ALERTPATCH
```

### Resident Mode
`Insight RESIDENT` stays in memory and records the names of running tasks every 5 seconds, in memory that survives a reset. It also installs a small startup module that reads the crashed task's name and command early in the next boot. The next time you run Insight, it can name the program that crashed. Nothing survives switching the machine off.

Run `Insight RESIDENT` again to stop it. To free the memory it leaves behind for the next reset, stop the resident and then run `Insight RELEASEJOURNAL`.

### Alert Requester
`Insight RESIDENT ALERTPATCH` also shows alerts in a requester as they happen, including CPU exceptions such as an illegal instruction:

- A recoverable alert has a **Continue** button
- A dead-end alert has **Reboot** and **Suspend** buttons. Suspend leaves the failed task stopped so that you can save your work elsewhere

The requester shows the error code, task, stack use and the Insight for the error. The normal system alert still appears where a requester would not be safe: graphics, layers and intuition alerts, dead-end exec alerts, and failures in interrupts or while multitasking is disabled.

### Location and Stacktrace
If [SegTracker](https://aminet.net/package/dev/debug/SegTracker) is running, the requester also shows where the alert came from and which functions led there, as file name, hunk and offset.

With SegTracker 47 or later started with its `LOADSYMBOLS` option, source file names and line numbers are shown instead. The program must be compiled with line debug information (`DEBUG=LINE` in SAS/C), linked without stripping it, and loaded after SegTracker was started.

### ToolTypes
`RESIDENT`, `ALERTPATCH` and `RELEASEJOURNAL` also work as ToolTypes in the Insight icon. An icon with the `RESIDENT` ToolType only starts or stops the resident; it does not show the last alert. To do both at startup, put two copies of Insight in `SYS:WBStartup/` under different names, only one of them with the ToolType.

### TestAlert
`TestAlert` deliberately causes an alert, for testing. **Save your work first.** Run it from the Shell:

```bash
TestAlert 01000009  # Raise a recoverable alert
TestAlert 80000003  # Raise a dead-end alert
TestAlert TRAP 4    # Cause a real CPU exception: 3-8, A or B
```

## Error Categories

Insight provides comprehensive coverage of Amiga system errors:

- **CPU Exceptions (0x01-0x1F)** - Task held, bus error, illegal instruction, etc.
- **File System Errors (0x20-0x2F)** - Disk read/write, file not found, permissions
- **Floating Point Errors (0x30-0x37)** - FPU exceptions, divide by zero, overflow
- **Memory Protection (0x80-0x8F)** - Access violations, protection faults
- **System Errors (0x100-0x10F)** - Resource exhaustion, configuration errors
- **Library-Specific Errors** - Exec, Graphics, Intuition, DOS, Workbench
- **Deadend Alerts (0x80000000+)** - Fatal, unrecoverable errors

## Building from Source

### Requirements
- SAS/C compiler 6.58
- NDK 3.2
- ToolKit

### Build Commands
```bash
# Using SMakefile
cd Source/
smake         ;Will build Insight and TestAlert
smake install ;Will copy both to the SDK/Tools drawer in the project directory
```

## Installation

1. Find the Insight executable and matching icon in SDK/Tools/ in this distribution
2. Place in `SYS:WBStartup/` or your preferred location. If installed in WBStartup, it will run on boot, doing nothing unless there was a LastAlert from the previous session crashing

## ChangeLog

### Version 47.8 (27.12.2026)

- Added RESIDENT mode, which records task names across a reset so the crashed program can be named
- Added ALERTPATCH option to show alerts and CPU exceptions in a requester
- Added location and stacktrace when SegTracker is running, with source lines if it has loaded symbols
- Added RELEASEJOURNAL option to free the memory kept across a reset
- Added RESIDENT, ALERTPATCH and RELEASEJOURNAL ToolTypes
- Added decoding of alert codes that are not in the database, from their subsystem, general and specific parts
- Added TestAlert command to raise test alerts and CPU exceptions
- Task name and address are now shown on one line
- Fixed the task address being read from the wrong LastAlert entry
- Fixed some error codes in the database not being found

### Version 47.7 (6.4.2026)

- Added lookup of the task name if the task is still running

### Version 47.6 (14.3.2026)

- Added MMU library error codes
- Added and changed some codes to reflect AmigaOS 3.2 changes to alert codes

### Version 47.5 (1.2.2026)

- Improved Insights for utility.library with remaining missing error codes added

### Version 47.4 (13.11.2025)

- Improved Insights given for FPU instruction exceptions
- Fixed error code validation, error matching and output formatting in command line mode
- Optimised error code look up to use a binary search instead of a linear search
- Added implicit error code lookup to command line parsing
- Removed VERBOSE/S option as previously only used for debugging

### Version 47.3 (27.08.2025)

- Fixed reading of LastAlert finally and properly 
- Removed debugging output

### Version 47.2 (26.08.2025)

- Fixed what could be considered a fairly serious bug in that reading LastAlert from SysBase was corrupted
- Added additional error codes for some 

### Version 47.1 (17.08.2025)
- Initial release
- Comprehensive error database (200+ codes)
- Workbench and command-line modes
- Reaction-based GUI

## About [amigazen project](http://www.amigazen.com)

*A web, suddenly*

*Forty years meditation*

*Minds awaken, free*

**amigazen project** uses modern software development tools and methods to update and rerelease classic Amiga open source software. Our upcoming releases include a new AWeb, and a new Amiga Python 2.

Key to our approach is ensuring every project can be built with the same common set of development tools and configurations, so we created the ToolKit project to provide a standard configuration for Amiga development. All *amigazen project* releases will be guaranteed to build against the ToolKit standard so that anyone can download and begin contributing straightaway without having to tailor the toolchain for their own setup.

Our philosophy is based on openness:

*Open* to anyone and everyone	- *Open* source and free for all	- *Open* your mind and create!

PRs for all of our projects are gratefully received at [GitHub](https://github.com/amigazen/). While our focus now is on classic 68k software, we do intend that all amigazen project releases can be ported to other Amiga-like systems including AROS and MorphOS where feasible.

## About ToolKit

**ToolKit** exists to solve the problem that most Amiga software was written in the 1980s and 90s, by individuals working alone, each with their own preferred setup for where their dev tools are run from, where their include files, static libs and other toolchain artifacts could be found, which versions they used and which custom modifications they made. Open source collaboration did not exist then as we know it now. 

**ToolKit** from amigazen project is a work in progress to make a standardised installation of not just the Native Developer Kit, but the compilers, build tools and third party components needed to be able to consistently build projects in collaboration with others, without each contributor having to change build files to work with their particular toolchain configuration. 

All *amigazen project* releases will release in a ready to build configuration according to the ToolKit standard.

Each component of **ToolKit** is open source and like *Insight* here will have it's own github repo, while ToolKit itself will be released at https://github.com/amigazen/ToolKit as an easy to install package containing the redistributable components, as well as scripts to easily install the parts that are not freely redistributable from archive.

## Contact 

- At GitHub https://github.com/amigazen/Insight
- on the web at http://www.amigazen.com/toolkit/ (Amiga browser compatible)
- or email toolkit@amigazen.com

## Acknowledgements

*Amiga* is a trademark of **Amiga Inc**. 

Inspired by the original LastAlert2 