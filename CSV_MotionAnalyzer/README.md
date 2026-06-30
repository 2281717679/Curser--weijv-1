# CMaxTracker CSV Motion Data Analyzer v2.0

## Overview

This program processes CSV motion data exported from CMaxTracker with the following features:

1. **CSV Import** - Load motion analysis data from CMaxTracker
2. **Unified Calibration** - Single calibration factor for both X and Y axes
3. **Playback Controls** - Slider and play/pause to view data at any time point
4. **Visualization** - Generate X/Y displacement charts and 2D trajectory plots
5. **Data Statistics** - Display detailed displacement and velocity statistics
6. **Data Export** - Export processed data (CSV/Excel/JSON)
7. **Report Generation** - Generate comprehensive analysis reports

## What's New in v2.0

- **Unified Calibration**: Single calibration factor applies to both X and Y axes (no separate settings)
- **Playback Slider**: Drag slider to view position at any time point, like the original CMaxTracker
- **Play/Pause Controls**: Animate through the data with adjustable speed
- **Current Position Display**: Real-time display of position, velocity, and index

## File Structure

```
CSV_MotionAnalyzer/
├── motion_analyzer.py      # Main GUI program (with playback)
├── quick_analyze.py        # Command-line quick analysis tool
├── 启动程序.bat            # Windows launcher (GUI)
├── start_quick.bat         # Windows launcher (CLI)
├── README.md               # This documentation
└── requirements.txt        # Python dependencies
```

## Installation

### Method 1: Using Launcher (Recommended)

Double-click `启动程序.bat` - the script will automatically check and install dependencies.

### Method 2: Manual Installation

1. Ensure Python 3.8+ is installed
2. Install dependencies:
```bash
pip install pandas numpy matplotlib openpyxl -i https://pypi.tuna.tsinghua.edu.cn/simple
```
3. Run the program:
```bash
# GUI version with playback controls
python motion_analyzer.py

# CLI version
python quick_analyze.py ../reference/test2.csv
```

## Usage Guide (GUI Version)

### 1. Import CSV File
- Click "Load CSV" button
- Select CSV file exported from CMaxTracker
- File info and statistics display in left panel

### 2. Set Calibration (Unified)

Based on reference documentation:
- **Default calibration factor**: 0.3335 um/px (applies to both X and Y)
- This factor converts pixels to physical units for both axes

In left panel:
- **Factor (um/px)**: Single value for both X and Y axes
- **Unit**: Choose display unit (um/mm/px/nm)
- Click "Apply" to update

### 3. Playback Controls

The playback section allows you to view data at any time point:

| Control | Description |
|---------|-------------|
| **Play/Pause Button** | Start or stop animation through the data |
| **Speed Slider** | Adjust playback speed (0.1x to 5.0x) |
| **Time Slider** | Drag to view position at any time point |
| **Time Display** | Shows current time and total time |

**Features:**
- During playback, the current position marker moves in real-time on all charts
- Drag the slider to jump to any time point
- Current position is shown as:
  - Red vertical line on X/Y displacement plots
  - Red dot with yellow border on 2D trajectory

### 4. Current Position Display

Shows real-time information:
- Index: Current data point index
- Time: Current time in seconds
- X/Y: Current displacement values
- Total: Total displacement (Euclidean distance)
- Vx/Vy: Current velocity (if available)

### 5. View Charts

The program automatically generates charts:

| Chart | Description |
|-------|-------------|
| X Displacement | X displacement over time with current position marker |
| Y Displacement | Y displacement over time with current position marker |
| 2D Trajectory | Object motion path in XY plane (color = time) |

Use checkboxes to control chart visibility.

### 6. Export and Report
- **Export Data**: Save processed data with calibration applied
- **Generate Report**: Create comprehensive PNG/PDF/SVG report

## Usage Guide (CLI Version)

For quick batch processing:

```bash
# Basic usage
python quick_analyze.py <csv_file_path>

# With output directory
python quick_analyze.py <csv_file_path> [output_dir]

# With custom calibration factor
python quick_analyze.py <csv_file_path> [output_dir] [calib_factor]

# Examples
python quick_analyze.py ../reference/test2.csv
python quick_analyze.py ../reference/test2.csv ./output
python quick_analyze.py ../reference/test2.csv ./output 0.3335
```

CLI version generates:
- `*_displacement_time_*.png` - X/Y displacement vs time
- `*_trajectory_2d_*.png` - 2D motion trajectory with direction arrows
- `*_velocity_*.png` - Velocity curves (if available)
- `*_report_*.png` - Comprehensive analysis report
- `*_processed_*.csv` - Processed data with calibration

## CSV File Format

Supported CSV format from CMaxTracker:

| Column | Description | Unit |
|--------|-------------|------|
| batch_index | Batch sequence | - |
| timestamp_us | Timestamp | μs |
| time_s | Time | seconds |
| vx_pps | X velocity | px/s |
| vy_pps | Y velocity | px/s |
| speed_pps | Resultant speed | px/s |
| variance | IWE variance | - |
| valid | Valid flag | 0/1 |
| displacement_x_px | X pixel displacement | px |
| displacement_y_px | Y pixel displacement | px |
| event_count | Event count | count |

## Calibration Guide

### Unified Calibration Factor

**Important**: v2.0 uses a single calibration factor for both X and Y axes.

Calculation:
```
Calibration Factor (um/px) = Actual Displacement (um) / Pixel Displacement (px)
```

**Example** (from reference docs):
- Actual Y-axis lift: 26.68 μm
- Program output Y pixel displacement: ~80 px
- **Calibration factor = 26.68 / 80 ≈ 0.3335 um/px**

This single factor is applied to both X and Y axes.

### Unit Conversion

- **μm → mm**: Divide by 1000
- **μm → nm**: Multiply by 1000
- **px → μm**: Multiply by calibration factor

## Data Analysis Example

Based on `test2.csv`:

| Metric | Value |
|--------|-------|
| Data Points | 437 |
| Time Span | ~21.96 seconds |
| X Final Displacement | -9.04 μm |
| Y Final Displacement | 5.02 μm |
| Total Displacement | 10.34 μm |
| Max Speed | 169.07 px/s |

### Key Findings

1. **X-axis motion**: Primarily leftward movement, range ~31.6 μm
2. **Y-axis motion**: Consistent upward movement, ~5 μm
3. **2D trajectory**: Complex motion with multiple direction changes
4. **Velocity profile**: Motion bursts interspersed with stationary periods

## Reference Parameters

### Sensor Parameters

| Parameter | Value |
|-----------|-------|
| Pixel Size | 4.86 μm x 4.86 μm |
| Resolution | 1280(H) x 720(V) px |
| Sensor Size | 6.221(H) x 3.499(V) mm |

### Lens Parameters (Macro)

| Parameter | Value |
|-----------|-------|
| Focal Length | 63.33 mm |
| Working Distance | 77.4 mm |
| Spatial Resolution | 5.9 μm/px |
| Optical Magnification | 0.82 |

## Troubleshooting

### Q1: Charts not displaying
- Ensure CSV format is correct
- Check required columns exist: time_s, displacement_x_px, displacement_y_px

### Q2: Calibrated values look incorrect
- Verify calibration factor is correct
- Default is 0.3335 um/px based on 26.68μm / 80px

### Q3: How to determine calibration factor
- Use known actual displacement
- Example: 26.68μm actual / 80px measured = 0.3335 um/px

### Q4: Playback not working
- Check if CSV file is loaded
- Ensure data contains valid time values

### Q5: Current position marker not showing
- Check "Show Current Position" checkbox is enabled
- Charts must be visible for marker to appear

### Q6: Program fails to start
- Check Python: `python --version`
- Install dependencies: `pip install pandas numpy matplotlib openpyxl`

## Changelog

### v2.0 (2026-06-24)
- **New**: Unified calibration (single factor for X/Y)
- **New**: Playback slider with play/pause controls
- **New**: Real-time current position display
- **New**: Current position markers on all charts
- **New**: Adjustable playback speed

### v1.0 (2026-06-24)
- Initial release
- CSV import, calibration, visualization, export

## References

- 开发进度总结.md
- 开发进度总结_2.0.md
- 资料链接地址和注意事项.md
- CVPR18_Gallego.pdf (CMax Algorithm Paper)

---

**Note**: This program processes exported CMaxTracker data. For real-time acquisition, use the main CMaxTracker application.
