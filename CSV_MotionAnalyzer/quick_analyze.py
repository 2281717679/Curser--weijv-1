"""
CMaxTracker CSV Motion Data Quick Analyzer (Unified Calibration)
Usage: python quick_analyze.py <csv_file_path> [output_dir] [calib_factor]
"""

import sys
import os
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from datetime import datetime

# Use DejaVu Sans for compatibility
plt.rcParams['font.family'] = 'DejaVu Sans'
plt.rcParams['axes.unicode_minus'] = False

# Default calibration factor (unified for both X and Y)
DEFAULT_CALIB = 0.3335  # um/px (26.68um / 80px)


def analyze_csv(csv_path, output_dir=None, calib_factor=DEFAULT_CALIB):
    """
    Analyze CSV file and generate charts
    
    Args:
        csv_path: Path to CSV file
        output_dir: Output directory (default: same as CSV)
        calib_factor: Unified calibration factor (um/px) for both X and Y
    """
    
    # Read CSV
    print(f"[INFO] Reading: {csv_path}")
    df = pd.read_csv(csv_path)
    print(f"[INFO] Loaded {len(df)} data points")
    
    # Apply unified calibration
    df['displacement_x_um'] = df['displacement_x_px'] * calib_factor
    df['displacement_y_um'] = df['displacement_y_px'] * calib_factor
    df['total_displacement_um'] = np.sqrt(df['displacement_x_um']**2 + df['displacement_y_um']**2)
    
    # Determine output directory
    if output_dir is None:
        output_dir = os.path.dirname(csv_path)
    os.makedirs(output_dir, exist_ok=True)
    
    # Generate filenames
    base_name = os.path.splitext(os.path.basename(csv_path))[0]
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    
    time = df['time_s']
    
    # ===== Chart 1: X/Y Displacement vs Time =====
    print("[INFO] Generating displacement curves...")
    fig1, axes = plt.subplots(2, 1, figsize=(12, 8))
    
    # X displacement
    axes[0].plot(time, df['displacement_x_um'], 'b-', linewidth=1.5, label='X Displacement')
    axes[0].fill_between(time, df['displacement_x_um'], alpha=0.3)
    axes[0].set_xlabel('Time (s)')
    axes[0].set_ylabel('Displacement (um)')
    axes[0].set_title(f'X Displacement vs Time - {base_name}')
    axes[0].grid(True, alpha=0.3)
    axes[0].legend()
    axes[0].axhline(y=0, color='k', linestyle='--', linewidth=0.5)
    
    # Y displacement
    axes[1].plot(time, df['displacement_y_um'], 'r-', linewidth=1.5, label='Y Displacement')
    axes[1].fill_between(time, df['displacement_y_um'], alpha=0.3, color='red')
    axes[1].set_xlabel('Time (s)')
    axes[1].set_ylabel('Displacement (um)')
    axes[1].set_title(f'Y Displacement vs Time - {base_name}')
    axes[1].grid(True, alpha=0.3)
    axes[1].legend()
    axes[1].axhline(y=0, color='k', linestyle='--', linewidth=0.5)
    
    fig1.tight_layout()
    fig1.savefig(os.path.join(output_dir, f'{base_name}_displacement_time_{timestamp}.png'), 
                dpi=150, bbox_inches='tight')
    plt.close(fig1)
    
    # ===== Chart 2: 2D Trajectory =====
    print("[INFO] Generating 2D trajectory...")
    fig2, ax = plt.subplots(figsize=(10, 10))
    
    # Color by time
    scatter = ax.scatter(df['displacement_x_um'], df['displacement_y_um'], 
                        c=time, cmap='viridis', s=15, alpha=0.7)
    ax.plot(df['displacement_x_um'], df['displacement_y_um'], 
           'k--', alpha=0.3, linewidth=0.5)
    
    # Mark start and end
    ax.scatter(df['displacement_x_um'].iloc[0], df['displacement_y_um'].iloc[0], 
              color='green', s=150, marker='o', label='Start', zorder=5, edgecolors='black', linewidth=2)
    ax.scatter(df['displacement_x_um'].iloc[-1], df['displacement_y_um'].iloc[-1], 
              color='red', s=150, marker='s', label='End', zorder=5, edgecolors='black', linewidth=2)
    
    # Add colorbar
    cbar = plt.colorbar(scatter, ax=ax)
    cbar.set_label('Time (s)')
    
    ax.set_xlabel('X Displacement (um)')
    ax.set_ylabel('Y Displacement (um)')
    ax.set_title(f'2D Motion Trajectory - {base_name}\n(Color indicates time progression)')
    ax.grid(True, alpha=0.3)
    ax.legend()
    ax.axis('equal')
    
    # Add arrows indicating direction at regular intervals
    n_arrows = 5
    indices = np.linspace(0, len(df)-10, n_arrows, dtype=int)
    for idx in indices:
        dx = df['displacement_x_um'].iloc[idx+5] - df['displacement_x_um'].iloc[idx]
        dy = df['displacement_y_um'].iloc[idx+5] - df['displacement_y_um'].iloc[idx]
        ax.annotate('', xy=(df['displacement_x_um'].iloc[idx] + dx, 
                            df['displacement_y_um'].iloc[idx] + dy),
                   xytext=(df['displacement_x_um'].iloc[idx], 
                          df['displacement_y_um'].iloc[idx]),
                   arrowprops=dict(arrowstyle='->', color='orange', lw=1.5, alpha=0.7))
    
    fig2.tight_layout()
    fig2.savefig(os.path.join(output_dir, f'{base_name}_trajectory_2d_{timestamp}.png'), 
                dpi=150, bbox_inches='tight')
    plt.close(fig2)
    
    # ===== Chart 3: Velocity (if available) =====
    if 'vx_pps' in df.columns:
        print("[INFO] Generating velocity curves...")
        fig3, ax = plt.subplots(figsize=(12, 6))
        
        ax.plot(time, df['vx_pps'], 'b-', linewidth=1.5, label='Vx', alpha=0.8)
        ax.plot(time, df['vy_pps'], 'r-', linewidth=1.5, label='Vy', alpha=0.8)
        ax.plot(time, df['speed_pps'], 'g-', linewidth=2, label='Speed', alpha=0.9)
        
        ax.set_xlabel('Time (s)')
        ax.set_ylabel('Velocity (px/s)')
        ax.set_title(f'Velocity vs Time - {base_name}')
        ax.grid(True, alpha=0.3)
        ax.legend()
        ax.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
        
        fig3.tight_layout()
        fig3.savefig(os.path.join(output_dir, f'{base_name}_velocity_{timestamp}.png'), 
                    dpi=150, bbox_inches='tight')
        plt.close(fig3)
    
    # ===== Chart 4: Comprehensive Report =====
    print("[INFO] Generating comprehensive report...")
    fig4 = plt.figure(figsize=(16, 12))
    
    from matplotlib.gridspec import GridSpec
    gs = GridSpec(3, 2, figure=fig4, hspace=0.3, wspace=0.3)
    
    # X displacement
    ax1 = fig4.add_subplot(gs[0, 0])
    ax1.plot(time, df['displacement_x_um'], 'b-', linewidth=2)
    ax1.fill_between(time, df['displacement_x_um'], alpha=0.3)
    ax1.set_xlabel('Time (s)')
    ax1.set_ylabel('Displacement (um)')
    ax1.set_title('X Displacement')
    ax1.grid(True, alpha=0.3)
    
    # Y displacement
    ax2 = fig4.add_subplot(gs[0, 1])
    ax2.plot(time, df['displacement_y_um'], 'r-', linewidth=2)
    ax2.fill_between(time, df['displacement_y_um'], alpha=0.3, color='red')
    ax2.set_xlabel('Time (s)')
    ax2.set_ylabel('Displacement (um)')
    ax2.set_title('Y Displacement')
    ax2.grid(True, alpha=0.3)
    
    # Velocity
    ax3 = fig4.add_subplot(gs[1, 0])
    if 'vx_pps' in df.columns:
        ax3.plot(time, df['vx_pps'], 'b-', linewidth=1.5, label='Vx', alpha=0.8)
        ax3.plot(time, df['vy_pps'], 'r-', linewidth=1.5, label='Vy', alpha=0.8)
        ax3.plot(time, df['speed_pps'], 'g-', linewidth=2, label='Speed', alpha=0.9)
        ax3.set_xlabel('Time (s)')
        ax3.set_ylabel('Velocity (px/s)')
        ax3.set_title('Velocity')
        ax3.legend()
        ax3.grid(True, alpha=0.3)
    else:
        ax3.text(0.5, 0.5, 'No velocity data', ha='center', va='center')
    
    # 2D Trajectory
    ax4 = fig4.add_subplot(gs[1, 1])
    scatter = ax4.scatter(df['displacement_x_um'], df['displacement_y_um'], 
                       c=time, cmap='viridis', s=15, alpha=0.7)
    ax4.plot(df['displacement_x_um'], df['displacement_y_um'], 
            'k--', alpha=0.3, linewidth=0.5)
    ax4.scatter(df['displacement_x_um'].iloc[0], df['displacement_y_um'].iloc[0], 
              color='green', s=150, marker='o', label='Start', zorder=5, edgecolors='black', linewidth=2)
    ax4.scatter(df['displacement_x_um'].iloc[-1], df['displacement_y_um'].iloc[-1], 
              color='red', s=150, marker='s', label='End', zorder=5, edgecolors='black', linewidth=2)
    plt.colorbar(scatter, ax=ax4, label='Time (s)')
    ax4.set_xlabel('X Displacement (um)')
    ax4.set_ylabel('Y Displacement (um)')
    ax4.set_title('2D Trajectory')
    ax4.legend()
    ax4.axis('equal')
    ax4.grid(True, alpha=0.3)
    
    # Statistics text
    ax5 = fig4.add_subplot(gs[2, :])
    ax5.axis('off')
    
    stats_text = f"""
{'='*60}
              MOTION DATA ANALYSIS REPORT
{'='*60}

[File Information]
  Filename: {os.path.basename(csv_path)}
  Data Points: {len(df)}
  Time Span: {df['time_s'].max() - df['time_s'].min():.3f} seconds

[Calibration Parameters]
  Unified Calibration Factor: {calib_factor:.4f} um/px
  (Applied to both X and Y axes)

[X-Axis Displacement]
  Final Displacement: {df['displacement_x_um'].iloc[-1]:.4f} um
  Displacement Range: {df['displacement_x_um'].max() - df['displacement_x_um'].min():.4f} um
  Average: {df['displacement_x_um'].mean():.4f} um
  Std Dev: {df['displacement_x_um'].std():.4f} um

[Y-Axis Displacement]
  Final Displacement: {df['displacement_y_um'].iloc[-1]:.4f} um
  Displacement Range: {df['displacement_y_um'].max() - df['displacement_y_um'].min():.4f} um
  Average: {df['displacement_y_um'].mean():.4f} um
  Std Dev: {df['displacement_y_um'].std():.4f} um

[Total Displacement]
  Final Total: {df['total_displacement_um'].iloc[-1]:.4f} um
  Maximum: {df['total_displacement_um'].max():.4f} um

[Event Statistics]
  Average Events: {df['event_count'].mean():.0f}
  Total Events: {df['event_count'].sum():.0f}

{'='*60}
Generated: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}
{'='*60}
    """
    
    ax5.text(0.05, 0.5, stats_text, fontsize=10, family='monospace',
            verticalalignment='center', bbox=dict(boxstyle='round', 
            facecolor='wheat', alpha=0.5))
    
    fig4.suptitle(f'CMaxTracker Motion Analysis Report\n{os.path.basename(csv_path)}', 
                 fontsize=14, fontweight='bold')
    
    report_path = os.path.join(output_dir, f'{base_name}_report_{timestamp}.png')
    fig4.savefig(report_path, dpi=150, bbox_inches='tight')
    plt.close(fig4)
    
    # Export processed data
    output_csv = os.path.join(output_dir, f'{base_name}_processed_{timestamp}.csv')
    df_export = df.copy()
    df_export['calibration_factor_um_per_px'] = calib_factor
    df_export['unit'] = 'um'
    df_export.to_csv(output_csv, index=False)
    
    # Print statistics
    print("\n" + "="*60)
    print("                    DATA STATISTICS")
    print("="*60)
    print(f"\n[Displacement]")
    print(f"  X Final: {df['displacement_x_um'].iloc[-1]:.4f} um")
    print(f"  Y Final: {df['displacement_y_um'].iloc[-1]:.4f} um")
    print(f"  Total:   {df['total_displacement_um'].iloc[-1]:.4f} um")
    print(f"\n[Event Count]")
    print(f"  Average: {df['event_count'].mean():.0f}")
    print(f"  Total:   {df['event_count'].sum():.0f}")
    print("="*60)
    
    print(f"\n[SUCCESS] Analysis Complete!")
    print(f"  Displacement Time Chart: {base_name}_displacement_time_{timestamp}.png")
    print(f"  2D Trajectory: {base_name}_trajectory_2d_{timestamp}.png")
    if 'vx_pps' in df.columns:
        print(f"  Velocity Chart: {base_name}_velocity_{timestamp}.png")
    print(f"  Comprehensive Report: {base_name}_report_{timestamp}.png")
    print(f"  Processed Data: {base_name}_processed_{timestamp}.csv")
    print(f"\nOutput Directory: {output_dir}")
    
    return output_dir


def main():
    if len(sys.argv) < 2:
        print("Usage: python quick_analyze.py <csv_file_path> [output_dir] [calib_factor]")
        print("\nExamples:")
        print("  python quick_analyze.py ../reference/test2.csv")
        print("  python quick_analyze.py ../reference/test2.csv ./output")
        print("  python quick_analyze.py ../reference/test2.csv ./output 0.3335")
        print("\nDefault calibration factor: 0.3335 um/px (26.68um / 80px)")
        print("Note: Unified calibration factor applies to both X and Y axes")
        sys.exit(1)
    
    csv_path = sys.argv[1]
    output_dir = sys.argv[2] if len(sys.argv) > 2 else None
    calib_factor = float(sys.argv[3]) if len(sys.argv) > 3 else DEFAULT_CALIB
    
    if not os.path.exists(csv_path):
        print(f"[ERROR] File not found: {csv_path}")
        sys.exit(1)
    
    print("="*60)
    print("    CMaxTracker CSV Quick Analyzer")
    print("    (Unified Calibration Version)")
    print("="*60)
    print(f"\nInput File: {csv_path}")
    print(f"Unified Calibration Factor: {calib_factor} um/px (X and Y)")
    print("")
    
    try:
        result_dir = analyze_csv(csv_path, output_dir, calib_factor)
        print(f"\n[SUCCESS] All files saved to: {result_dir}")
    except Exception as e:
        print(f"\n[ERROR] Analysis failed: {str(e)}")
        import traceback
        traceback.print_exc()
        sys.exit(1)


if __name__ == "__main__":
    main()
