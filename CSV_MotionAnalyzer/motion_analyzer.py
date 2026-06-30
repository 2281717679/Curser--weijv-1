"""
CMaxTracker CSV Motion Data Analyzer v2.0
Features: Import CSV, unified calibration, playback slider, generate charts, export data
"""

import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg, NavigationToolbar2Tk
from matplotlib.figure import Figure
import matplotlib.patches as patches
import os
from datetime import datetime

# Use DejaVu Sans for compatibility
plt.rcParams['font.family'] = 'DejaVu Sans'
plt.rcParams['axes.unicode_minus'] = False


class MotionAnalyzerApp:
    def __init__(self, root):
        self.root = root
        self.root.title("CMaxTracker CSV Motion Analyzer v2.0")
        # Start with a reasonable size, but allow full expansion
        self.root.geometry("1400x800")
        self.root.minsize(1200, 700)
        
        # Data storage
        self.df = None
        self.calibration_factor = 0.3335  # um/px (unified)
        self.unit_name = "um"
        self.file_path = ""
        self.current_index = 0
        self.is_playing = False
        self.play_after_id = None
        
        # Playback speed (ms between frames)
        self.play_speed = 100  # default 100ms
        
        # Default parameters
        self.default_params = {
            'spatial_resolution_um_per_px': 0.3335,  # 26.68um / 80px
        }
        
        # Plot elements for dynamic updates
        self.plot_elements = {}
        
        self.setup_ui()
        
    def setup_ui(self):
        """Setup user interface"""
        # Main frame
        main_frame = ttk.Frame(self.root, padding="5")
        main_frame.grid(row=0, column=0, sticky=(tk.W, tk.E, tk.N, tk.S))
        
        self.root.columnconfigure(0, weight=1)
        self.root.rowconfigure(0, weight=1)
        main_frame.columnconfigure(1, weight=1)
        main_frame.rowconfigure(2, weight=1)  # Chart area gets all vertical expansion
        
        # === Top Toolbar ===
        toolbar = ttk.Frame(main_frame)
        toolbar.grid(row=0, column=0, columnspan=2, sticky=(tk.W, tk.E), pady=3)
        
        ttk.Button(toolbar, text="Load CSV", command=self.load_csv).pack(side=tk.LEFT, padx=3)
        ttk.Button(toolbar, text="Export Data", command=self.export_data).pack(side=tk.LEFT, padx=3)
        ttk.Button(toolbar, text="Generate Report", command=self.generate_report).pack(side=tk.LEFT, padx=3)
        ttk.Button(toolbar, text="Reset", command=self.reset_params).pack(side=tk.LEFT, padx=3)
        
        ttk.Separator(toolbar, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=10, pady=2)
        
        self.status_label = ttk.Label(toolbar, text="Ready - Please load CSV file")
        self.status_label.pack(side=tk.LEFT, padx=10)
        
        # === Playback Control Bar (Compact single row) ===
        self.playback_frame = ttk.LabelFrame(main_frame, text="Playback Control", padding="3")
        self.playback_frame.grid(row=1, column=0, columnspan=2, sticky=(tk.W, tk.E), pady=2)
        # Configure columns: fixed for controls, expanding for time slider
        self.playback_frame.columnconfigure(0, weight=0)   # Play button
        self.playback_frame.columnconfigure(1, weight=0)   # Speed label
        self.playback_frame.columnconfigure(2, weight=0)   # Speed scale
        self.playback_frame.columnconfigure(3, weight=0)   # Speed value
        self.playback_frame.columnconfigure(4, weight=0)   # Separator
        self.playback_frame.columnconfigure(5, weight=0)   # Time label
        self.playback_frame.columnconfigure(6, weight=1)   # Time slider - EXPANDS
        self.playback_frame.columnconfigure(7, weight=0)   # Time display
        
        # Single row layout for compact height
        # Play/Pause button (compact)
        self.play_btn = ttk.Button(self.playback_frame, text="Play", command=self.toggle_playback, width=6)
        self.play_btn.grid(row=0, column=0, padx=3, pady=1)
        
        # Speed control (compact)
        ttk.Label(self.playback_frame, text="Speed:").grid(row=0, column=1, padx=(5, 2), sticky=tk.E)
        self.speed_var = tk.DoubleVar(value=1.0)
        speed_scale = ttk.Scale(self.playback_frame, from_=0.1, to=5.0, orient=tk.HORIZONTAL,
                               variable=self.speed_var, command=self.on_speed_change, length=80)
        speed_scale.grid(row=0, column=2, padx=1, sticky=tk.W)
        self.speed_label = ttk.Label(self.playback_frame, text="1.0x", width=5)
        self.speed_label.grid(row=0, column=3, padx=1)
        
        # Separator
        ttk.Separator(self.playback_frame, orient=tk.VERTICAL).grid(row=0, column=4, padx=5, pady=2, sticky=(tk.N, tk.S))
        
        # Time label
        ttk.Label(self.playback_frame, text="Time:").grid(row=0, column=5, padx=(2, 2), sticky=tk.E)
        
        # Time slider - EXTRA WIDE, expands to fill all available space
        self.time_slider = ttk.Scale(self.playback_frame, from_=0, to=100, orient=tk.HORIZONTAL,
                                     command=self.on_slider_change, length=600)  # Minimum 600px
        self.time_slider.grid(row=0, column=6, padx=2, sticky=(tk.W, tk.E))
        
        # Time display and position info
        self.time_label = ttk.Label(self.playback_frame, text="0.0/0.0s | Idx:0 | X:0.000 Y:0.000", 
                                    width=32, font=('Courier', 9))
        self.time_label.grid(row=0, column=7, padx=5)
        
        # === Left Control Panel ===
        left_frame = ttk.Frame(main_frame)
        left_frame.grid(row=2, column=0, sticky=(tk.N, tk.W, tk.S, tk.E), padx=3, pady=3)
        left_frame.columnconfigure(0, weight=1)
        left_frame.rowconfigure(4, weight=1)  # Stats area expands
        
        # File info (compact)
        file_frame = ttk.LabelFrame(left_frame, text="File Info", padding="3")
        file_frame.grid(row=0, column=0, sticky=(tk.W, tk.E), pady=2)
        
        self.file_info_text = tk.Text(file_frame, height=4, width=28, wrap=tk.WORD, font=('Arial', 9))
        self.file_info_text.pack(fill=tk.BOTH, expand=True)
        self.file_info_text.insert("1.0", "No file loaded")
        self.file_info_text.config(state=tk.DISABLED)
        
        # Calibration parameters (compact)
        calib_frame = ttk.LabelFrame(left_frame, text="Calibration", padding="3")
        calib_frame.grid(row=1, column=0, sticky=(tk.W, tk.E), pady=2)
        
        # Unified calibration factor
        ttk.Label(calib_frame, text="Factor (um/px):").grid(row=0, column=0, sticky=tk.W, pady=1)
        self.calib_var = tk.DoubleVar(value=self.default_params['spatial_resolution_um_per_px'])
        ttk.Entry(calib_frame, textvariable=self.calib_var, width=10).grid(row=0, column=1, pady=1)
        
        # Unit selection
        ttk.Label(calib_frame, text="Unit:").grid(row=1, column=0, sticky=tk.W, pady=1)
        self.unit_var = tk.StringVar(value="um")
        unit_combo = ttk.Combobox(calib_frame, textvariable=self.unit_var, 
                                   values=["um", "mm", "px", "nm"], width=8, state="readonly")
        unit_combo.grid(row=1, column=1, pady=1)
        unit_combo.bind('<<ComboboxSelected>>', self.on_unit_change)
        
        # Apply button
        ttk.Button(calib_frame, text="Apply", command=self.apply_calibration, width=8).grid(row=2, column=0, columnspan=2, pady=2)
        
        # Chart controls (moved up for priority)
        chart_ctrl_frame = ttk.LabelFrame(left_frame, text="Chart Controls", padding="3")
        chart_ctrl_frame.grid(row=2, column=0, sticky=(tk.W, tk.E), pady=2)
        
        self.show_x_var = tk.BooleanVar(value=True)
        self.show_y_var = tk.BooleanVar(value=True)
        self.show_trajectory_var = tk.BooleanVar(value=True)
        self.show_current_var = tk.BooleanVar(value=True)
        
        ttk.Checkbutton(chart_ctrl_frame, text="Show X", 
                       variable=self.show_x_var, command=self.update_plots).grid(row=0, column=0, sticky=tk.W)
        ttk.Checkbutton(chart_ctrl_frame, text="Show Y", 
                       variable=self.show_y_var, command=self.update_plots).grid(row=1, column=0, sticky=tk.W)
        ttk.Checkbutton(chart_ctrl_frame, text="Trajectory", 
                       variable=self.show_trajectory_var, command=self.update_plots).grid(row=0, column=1, sticky=tk.W)
        ttk.Checkbutton(chart_ctrl_frame, text="Cursor", 
                       variable=self.show_current_var, command=self.update_current_marker).grid(row=1, column=1, sticky=tk.W)
        
        # Current position display
        pos_frame = ttk.LabelFrame(left_frame, text="Current Position", padding="3")
        pos_frame.grid(row=3, column=0, sticky=(tk.W, tk.E), pady=2)
        
        self.pos_text = tk.Text(pos_frame, height=5, width=26, wrap=tk.WORD, font=('Courier', 9))
        self.pos_text.pack(fill=tk.BOTH, expand=True)
        self.pos_text.insert("1.0", "No data")
        self.pos_text.config(state=tk.DISABLED)
        
        # Data statistics (gets remaining vertical space)
        stats_frame = ttk.LabelFrame(left_frame, text="Statistics", padding="3")
        stats_frame.grid(row=4, column=0, sticky=(tk.W, tk.E, tk.N, tk.S), pady=2)
        left_frame.rowconfigure(4, weight=1)
        
        self.stats_text = tk.Text(stats_frame, height=10, width=26, wrap=tk.WORD, font=('Arial', 9))
        self.stats_text.pack(fill=tk.BOTH, expand=True)
        self.stats_text.insert("1.0", "No data")
        self.stats_text.config(state=tk.DISABLED)
        
        # === Right Chart Area ===
        right_frame = ttk.LabelFrame(main_frame, text="Data Visualization", padding="3")
        right_frame.grid(row=2, column=1, sticky=(tk.N, tk.E, tk.W, tk.S), padx=3, pady=3)
        right_frame.columnconfigure(0, weight=1)
        right_frame.rowconfigure(0, weight=1)
        
        # Create matplotlib figure (smaller default size)
        self.fig = Figure(figsize=(10, 8), dpi=100, tight_layout=True)
        self.canvas = FigureCanvasTkAgg(self.fig, right_frame)
        self.canvas.get_tk_widget().grid(row=0, column=0, sticky=(tk.N, tk.E, tk.W, tk.S))
        
        # Add toolbar (compact)
        toolbar_frame = ttk.Frame(right_frame)
        toolbar_frame.grid(row=1, column=0, sticky=(tk.W, tk.E), pady=1)
        self.toolbar = NavigationToolbar2Tk(self.canvas, toolbar_frame)
        self.toolbar.update()
        
        # Initialize empty plot
        self.init_empty_plot()
        
    def init_empty_plot(self):
        """Initialize empty plot"""
        self.fig.clear()
        ax = self.fig.add_subplot(111)
        ax.text(0.5, 0.5, 'Please load CSV file to view data', 
               horizontalalignment='center', verticalalignment='center',
               transform=ax.transAxes, fontsize=14)
        ax.set_xticks([])
        ax.set_yticks([])
        self.canvas.draw()
        
    def load_csv(self):
        """Load CSV file"""
        file_path = filedialog.askopenfilename(
            title="Select CSV File",
            filetypes=[("CSV files", "*.csv"), ("All files", "*.*")]
        )
        
        if not file_path:
            return
            
        try:
            self.df = pd.read_csv(file_path)
            self.file_path = file_path
            
            # Validate required columns
            required_cols = ['time_s', 'displacement_x_px', 'displacement_y_px']
            missing_cols = [col for col in required_cols if col not in self.df.columns]
            
            if missing_cols:
                messagebox.showerror("Error", f"CSV missing required columns: {missing_cols}")
                return
                
            # Reset current index
            self.current_index = 0
            
            # Configure slider
            self.time_slider.config(from_=0, to=len(self.df)-1)
            self.time_slider.set(0)
            
            # Apply calibration
            self.apply_calibration()
            
            # Update UI
            self.update_file_info()
            self.update_stats()
            self.update_plots()
            self.update_position_display()
            
            self.status_label.config(text=f"Loaded: {os.path.basename(file_path)} ({len(self.df)} rows)")
            messagebox.showinfo("Success", f"CSV loaded successfully!\nTotal {len(self.df)} data points")
            
        except Exception as e:
            messagebox.showerror("Error", f"Failed to load CSV:\n{str(e)}")
            
    def apply_calibration(self):
        """Apply calibration parameters (unified factor)"""
        if self.df is None:
            return
            
        # Get unified calibration factor
        calib = self.calib_var.get()
        
        # Adjust based on unit
        unit = self.unit_var.get()
        if unit == "um":
            factor = 1.0
        elif unit == "mm":
            factor = 0.001
        elif unit == "nm":
            factor = 1000.0
        else:  # px
            factor = 0.0  # Special handling
            
        self.calibration_factor = calib * factor if factor > 0 else 1.0
        self.unit_name = unit
        
        # Calculate physical displacement
        if unit == "px":
            self.df['displacement_x'] = self.df['displacement_x_px']
            self.df['displacement_y'] = self.df['displacement_y_px']
        else:
            self.df['displacement_x'] = self.df['displacement_x_px'] * self.calibration_factor
            self.df['displacement_y'] = self.df['displacement_y_px'] * self.calibration_factor
            
        # Calculate total displacement (Euclidean distance)
        self.df['total_displacement'] = np.sqrt(
            self.df['displacement_x']**2 + self.df['displacement_y']**2
        )
        
        # Update charts
        self.update_plots()
        self.update_stats()
        self.update_position_display()
        
    def on_unit_change(self, event=None):
        """Handle unit change"""
        self.apply_calibration()
        
    def on_slider_change(self, value):
        """Handle slider position change"""
        if self.df is None:
            return
            
        idx = int(float(value))
        self.current_index = max(0, min(idx, len(self.df)-1))
        self.update_position_display()
        self.update_current_marker()
        
    def on_speed_change(self, value):
        """Handle playback speed change"""
        speed = float(value)
        self.speed_label.config(text=f"{speed:.1f}x")
        # Update playback speed (inverse relationship)
        self.play_speed = int(200 / speed)
        
    def toggle_playback(self):
        """Toggle play/pause"""
        if self.df is None:
            messagebox.showwarning("Warning", "Please load CSV file first")
            return
            
        if self.is_playing:
            self.stop_playback()
        else:
            self.start_playback()
            
    def start_playback(self):
        """Start playback"""
        self.is_playing = True
        self.play_btn.config(text="Pause")
        self.play_next_frame()
        
    def stop_playback(self):
        """Stop playback"""
        self.is_playing = False
        self.play_btn.config(text="Play")
        if self.play_after_id:
            self.root.after_cancel(self.play_after_id)
            self.play_after_id = None
            
    def play_next_frame(self):
        """Play next frame"""
        if not self.is_playing or self.df is None:
            return
            
        # Move to next index
        next_idx = self.current_index + 1
        if next_idx >= len(self.df):
            # Loop back to start or stop
            next_idx = 0
            
        self.current_index = next_idx
        self.time_slider.set(next_idx)
        self.update_position_display()
        self.update_current_marker()
        
        # Schedule next frame
        self.play_after_id = self.root.after(self.play_speed, self.play_next_frame)
        
    def update_file_info(self):
        """Update file info display"""
        if self.df is None:
            return
            
        info = f"Filename: {os.path.basename(self.file_path)}\n"
        info += f"Data Points: {len(self.df)}\n"
        info += f"Time Range: {self.df['time_s'].min():.3f}s ~ {self.df['time_s'].max():.3f}s\n"
        info += f"Time Span: {self.df['time_s'].max() - self.df['time_s'].min():.3f}s\n"
        
        if 'vx_pps' in self.df.columns:
            info += f"\nVelocity Range:\n"
            info += f"  Vx: {self.df['vx_pps'].min():.1f} ~ {self.df['vx_pps'].max():.1f} px/s\n"
            info += f"  Vy: {self.df['vy_pps'].min():.1f} ~ {self.df['vy_pps'].max():.1f} px/s\n"
            
        info += f"\nEvent Count Range:\n"
        info += f"  {self.df['event_count'].min()} ~ {self.df['event_count'].max()}"
        
        self.file_info_text.config(state=tk.NORMAL)
        self.file_info_text.delete("1.0", tk.END)
        self.file_info_text.insert("1.0", info)
        self.file_info_text.config(state=tk.DISABLED)
        
    def update_stats(self):
        """Update statistics display"""
        if self.df is None or 'displacement_x' not in self.df.columns:
            return
            
        unit = self.unit_name
        
        stats = f"=== Displacement Statistics ({unit}) ===\n\n"
        
        # X displacement
        stats += f"[X-Axis Displacement]\n"
        stats += f"  Min: {self.df['displacement_x'].min():.4f} {unit}\n"
        stats += f"  Max: {self.df['displacement_x'].max():.4f} {unit}\n"
        stats += f"  Mean: {self.df['displacement_x'].mean():.4f} {unit}\n"
        stats += f"  Final: {self.df['displacement_x'].iloc[-1]:.4f} {unit}\n"
        stats += f"  Range: {self.df['displacement_x'].max() - self.df['displacement_x'].min():.4f} {unit}\n\n"
        
        # Y displacement
        stats += f"[Y-Axis Displacement]\n"
        stats += f"  Min: {self.df['displacement_y'].min():.4f} {unit}\n"
        stats += f"  Max: {self.df['displacement_y'].max():.4f} {unit}\n"
        stats += f"  Mean: {self.df['displacement_y'].mean():.4f} {unit}\n"
        stats += f"  Final: {self.df['displacement_y'].iloc[-1]:.4f} {unit}\n"
        stats += f"  Range: {self.df['displacement_y'].max() - self.df['displacement_y'].min():.4f} {unit}\n\n"
        
        # Total displacement
        stats += f"[Total Displacement]\n"
        stats += f"  Max: {self.df['total_displacement'].max():.4f} {unit}\n"
        stats += f"  Final: {self.df['total_displacement'].iloc[-1]:.4f} {unit}\n\n"
        
        # Velocity statistics (if available)
        if 'vx_pps' in self.df.columns:
            stats += f"=== Velocity Statistics (px/s) ===\n\n"
            stats += f"[X-Velocity]\n"
            stats += f"  Min: {self.df['vx_pps'].min():.2f}\n"
            stats += f"  Max: {self.df['vx_pps'].max():.2f}\n"
            stats += f"  Mean: {self.df['vx_pps'].mean():.2f}\n\n"
            
            stats += f"[Y-Velocity]\n"
            stats += f"  Min: {self.df['vy_pps'].min():.2f}\n"
            stats += f"  Max: {self.df['vy_pps'].max():.2f}\n"
            stats += f"  Mean: {self.df['vy_pps'].mean():.2f}\n\n"
            
            stats += f"[Speed]\n"
            stats += f"  Max: {self.df['speed_pps'].max():.2f} px/s\n"
            stats += f"  Mean: {self.df['speed_pps'].mean():.2f} px/s"
        
        self.stats_text.config(state=tk.NORMAL)
        self.stats_text.delete("1.0", tk.END)
        self.stats_text.insert("1.0", stats)
        self.stats_text.config(state=tk.DISABLED)
        
    def update_position_display(self):
        """Update current position display"""
        if self.df is None or self.current_index >= len(self.df):
            return
            
        idx = self.current_index
        row = self.df.iloc[idx]
        unit = self.unit_name
        
        # Update time and position label (compact single line)
        total_time = self.df['time_s'].iloc[-1]
        current_time = row['time_s']
        time_text = f"{current_time:.1f}/{total_time:.1f}s | Idx:{idx} | X:{row['displacement_x']:.3f} Y:{row['displacement_y']:.3f}"
        self.time_label.config(text=time_text)
        
        # Update position text (in left panel)
        pos_text = f"Index: {idx}\n"
        pos_text += f"Time: {row['time_s']:.3f}s\n"
        pos_text += f"X: {row['displacement_x']:.4f} {unit}\n"
        pos_text += f"Y: {row['displacement_y']:.4f} {unit}\n"
        pos_text += f"Total: {row['total_displacement']:.4f} {unit}\n"
        if 'vx_pps' in self.df.columns:
            pos_text += f"Vx: {row['vx_pps']:.1f} px/s\n"
            pos_text += f"Vy: {row['vy_pps']:.1f} px/s"
        
        self.pos_text.config(state=tk.NORMAL)
        self.pos_text.delete("1.0", tk.END)
        self.pos_text.insert("1.0", pos_text)
        self.pos_text.config(state=tk.DISABLED)
        
    def update_plots(self):
        """Update all plots"""
        if self.df is None or 'displacement_x' not in self.df.columns:
            return
            
        # Clear old plots
        self.fig.clear()
        self.plot_elements.clear()
        
        # Determine number of subplots
        show_x = self.show_x_var.get()
        show_y = self.show_y_var.get()
        show_traj = self.show_trajectory_var.get()
        
        num_plots = sum([show_x, show_y, show_traj])
        if num_plots == 0:
            self.init_empty_plot()
            return
            
        # Create subplot layout
        if num_plots == 1:
            axes = [self.fig.add_subplot(111)]
        elif num_plots == 2:
            axes = [self.fig.add_subplot(211), self.fig.add_subplot(212)]
        else:  # 3 subplots
            axes = [
                self.fig.add_subplot(221),  # X displacement (top-left)
                self.fig.add_subplot(222),  # Y displacement (top-right)
                self.fig.add_subplot(212)   # 2D trajectory (bottom)
            ]
            
        unit = self.unit_name
        time = self.df['time_s']
        ax_idx = 0
        
        # Store axes for marker updates
        self.plot_elements['axes'] = axes
        
        # X displacement plot
        if show_x:
            ax = axes[ax_idx]
            ax_idx += 1
            ax.plot(time, self.df['displacement_x'], 'b-', linewidth=1.5, label='X Displacement', alpha=0.7)
            ax.fill_between(time, self.df['displacement_x'], alpha=0.2)
            ax.set_xlabel('Time (s)')
            ax.set_ylabel(f'Displacement ({unit})')
            ax.set_title('X Displacement vs Time')
            ax.grid(True, alpha=0.3)
            ax.legend()
            ax.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
            
            # Store for marker update
            self.plot_elements['ax_x'] = ax
            # Add vertical line for current position
            self.plot_elements['vline_x'] = ax.axvline(x=time.iloc[self.current_index], 
                                                       color='red', linestyle='--', linewidth=2, alpha=0.7)
            
        # Y displacement plot
        if show_y:
            ax = axes[ax_idx]
            ax_idx += 1
            ax.plot(time, self.df['displacement_y'], 'r-', linewidth=1.5, label='Y Displacement', alpha=0.7)
            ax.fill_between(time, self.df['displacement_y'], alpha=0.2, color='red')
            ax.set_xlabel('Time (s)')
            ax.set_ylabel(f'Displacement ({unit})')
            ax.set_title('Y Displacement vs Time')
            ax.grid(True, alpha=0.3)
            ax.legend()
            ax.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
            
            # Store for marker update
            self.plot_elements['ax_y'] = ax
            self.plot_elements['vline_y'] = ax.axvline(x=time.iloc[self.current_index], 
                                                       color='red', linestyle='--', linewidth=2, alpha=0.7)
            
        # 2D trajectory plot
        if show_traj:
            ax = axes[-1] if num_plots == 3 else axes[ax_idx]
            
            # Color by time
            scatter = ax.scatter(self.df['displacement_x'], self.df['displacement_y'], 
                               c=time, cmap='viridis', s=10, alpha=0.5)
            
            # Add connecting line
            ax.plot(self.df['displacement_x'], self.df['displacement_y'], 
                   'k--', alpha=0.2, linewidth=0.5)
            
            # Mark start and end
            ax.scatter(self.df['displacement_x'].iloc[0], 
                      self.df['displacement_y'].iloc[0], 
                      color='green', s=100, marker='o', label='Start', zorder=5, edgecolors='black')
            ax.scatter(self.df['displacement_x'].iloc[-1], 
                      self.df['displacement_y'].iloc[-1], 
                      color='red', s=100, marker='s', label='End', zorder=5, edgecolors='black')
            
            # Add colorbar
            cbar = plt.colorbar(scatter, ax=ax)
            cbar.set_label('Time (s)')
            
            ax.set_xlabel(f'X Displacement ({unit})')
            ax.set_ylabel(f'Y Displacement ({unit})')
            ax.set_title('2D Motion Trajectory (Color = Time)')
            ax.grid(True, alpha=0.3)
            ax.legend()
            ax.axis('equal')
            
            # Store for marker update
            self.plot_elements['ax_traj'] = ax
            # Add current position marker
            current_x = self.df['displacement_x'].iloc[self.current_index]
            current_y = self.df['displacement_y'].iloc[self.current_index]
            self.plot_elements['current_marker'], = ax.plot(current_x, current_y, 
                                                             'ro', markersize=15, 
                                                             markeredgecolor='yellow', 
                                                             markeredgewidth=2,
                                                             label='Current', zorder=10)
            ax.legend()
            
        self.fig.tight_layout()
        self.canvas.draw()
        
    def update_current_marker(self):
        """Update current position marker on plots"""
        if self.df is None or not self.plot_elements:
            return
            
        # Check if showing current position
        if not self.show_current_var.get():
            # Hide markers
            if 'vline_x' in self.plot_elements and self.plot_elements['vline_x']:
                self.plot_elements['vline_x'].set_visible(False)
            if 'vline_y' in self.plot_elements and self.plot_elements['vline_y']:
                self.plot_elements['vline_y'].set_visible(False)
            if 'current_marker' in self.plot_elements and self.plot_elements['current_marker']:
                self.plot_elements['current_marker'].set_visible(False)
            self.canvas.draw()
            return
        
        # Show and update markers
        time = self.df['time_s']
        current_time = time.iloc[self.current_index]
        current_x = self.df['displacement_x'].iloc[self.current_index]
        current_y = self.df['displacement_y'].iloc[self.current_index]
        
        # Update X displacement vertical line
        if 'vline_x' in self.plot_elements and self.plot_elements['vline_x']:
            self.plot_elements['vline_x'].set_xdata([current_time, current_time])
            self.plot_elements['vline_x'].set_visible(True)
            
        # Update Y displacement vertical line
        if 'vline_y' in self.plot_elements and self.plot_elements['vline_y']:
            self.plot_elements['vline_y'].set_xdata([current_time, current_time])
            self.plot_elements['vline_y'].set_visible(True)
            
        # Update trajectory marker
        if 'current_marker' in self.plot_elements and self.plot_elements['current_marker']:
            self.plot_elements['current_marker'].set_data([current_x], [current_y])
            self.plot_elements['current_marker'].set_visible(True)
            
        self.canvas.draw()
        
    def export_data(self):
        """Export processed data"""
        if self.df is None:
            messagebox.showwarning("Warning", "Please load CSV file first")
            return
            
        file_path = filedialog.asksaveasfilename(
            title="Export Data",
            defaultextension=".csv",
            filetypes=[
                ("CSV files", "*.csv"),
                ("Excel files", "*.xlsx"),
                ("JSON files", "*.json"),
                ("All files", "*.*")
            ]
        )
        
        if not file_path:
            return
            
        try:
            ext = os.path.splitext(file_path)[1].lower()
            
            # Prepare export data
            export_df = self.df.copy()
            
            # Add calibration info
            export_df['calibration_factor_um_per_px'] = self.calib_var.get()
            export_df['unit'] = self.unit_name
            
            if ext == '.xlsx':
                export_df.to_excel(file_path, index=False, engine='openpyxl')
            elif ext == '.json':
                export_df.to_json(file_path, orient='records', indent=2)
            else:  # CSV
                export_df.to_csv(file_path, index=False)
                
            messagebox.showinfo("Success", f"Data exported to:\n{file_path}")
            
        except Exception as e:
            messagebox.showerror("Error", f"Export failed:\n{str(e)}")
            
    def generate_report(self):
        """Generate analysis report"""
        if self.df is None:
            messagebox.showwarning("Warning", "Please load CSV file first")
            return
            
        file_path = filedialog.asksaveasfilename(
            title="Save Report",
            defaultextension=".png",
            filetypes=[("PNG images", "*.png"), ("PDF documents", "*.pdf"), ("SVG images", "*.svg")]
        )
        
        if not file_path:
            return
            
        try:
            # Create high-quality report figure
            report_fig = Figure(figsize=(16, 12), dpi=150)
            
            # Use GridSpec layout
            from matplotlib.gridspec import GridSpec
            gs = GridSpec(3, 2, figure=report_fig, hspace=0.3, wspace=0.3)
            
            unit = self.unit_name
            time = self.df['time_s']
            
            # 1. X displacement
            ax1 = report_fig.add_subplot(gs[0, 0])
            ax1.plot(time, self.df['displacement_x'], 'b-', linewidth=2)
            ax1.fill_between(time, self.df['displacement_x'], alpha=0.3)
            ax1.set_xlabel('Time (s)')
            ax1.set_ylabel(f'Displacement ({unit})')
            ax1.set_title('X Displacement')
            ax1.grid(True, alpha=0.3)
            ax1.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
            
            # 2. Y displacement
            ax2 = report_fig.add_subplot(gs[0, 1])
            ax2.plot(time, self.df['displacement_y'], 'r-', linewidth=2)
            ax2.fill_between(time, self.df['displacement_y'], alpha=0.3, color='red')
            ax2.set_xlabel('Time (s)')
            ax2.set_ylabel(f'Displacement ({unit})')
            ax2.set_title('Y Displacement')
            ax2.grid(True, alpha=0.3)
            ax2.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
            
            # 3. Velocity (if available)
            ax3 = report_fig.add_subplot(gs[1, 0])
            if 'vx_pps' in self.df.columns:
                ax3.plot(time, self.df['vx_pps'], 'b-', linewidth=1.5, label='Vx', alpha=0.8)
                ax3.plot(time, self.df['vy_pps'], 'r-', linewidth=1.5, label='Vy', alpha=0.8)
                ax3.plot(time, self.df['speed_pps'], 'g-', linewidth=1.5, label='Speed', alpha=0.9)
                ax3.set_xlabel('Time (s)')
                ax3.set_ylabel('Velocity (px/s)')
                ax3.set_title('Velocity')
                ax3.legend()
                ax3.grid(True, alpha=0.3)
                ax3.axhline(y=0, color='k', linestyle='--', linewidth=0.5)
            else:
                ax3.text(0.5, 0.5, 'No velocity data', ha='center', va='center')
                
            # 4. 2D Trajectory
            ax4 = report_fig.add_subplot(gs[1, 1])
            scatter = ax4.scatter(self.df['displacement_x'], self.df['displacement_y'], 
                               c=time, cmap='viridis', s=15, alpha=0.7)
            ax4.plot(self.df['displacement_x'], self.df['displacement_y'], 
                    'k--', alpha=0.3, linewidth=0.5)
            ax4.scatter(self.df['displacement_x'].iloc[0], 
                       self.df['displacement_y'].iloc[0], 
                       color='green', s=150, marker='o', label='Start', zorder=5, edgecolors='black')
            ax4.scatter(self.df['displacement_x'].iloc[-1], 
                       self.df['displacement_y'].iloc[-1], 
                       color='red', s=150, marker='s', label='End', zorder=5, edgecolors='black')
            plt.colorbar(scatter, ax=ax4, label='Time (s)')
            ax4.set_xlabel(f'X Displacement ({unit})')
            ax4.set_ylabel(f'Y Displacement ({unit})')
            ax4.set_title('2D Trajectory')
            ax4.legend()
            ax4.axis('equal')
            ax4.grid(True, alpha=0.3)
            
            # 5. Statistics text
            ax5 = report_fig.add_subplot(gs[2, :])
            ax5.axis('off')
            
            stats_text = self.generate_stats_text()
            ax5.text(0.05, 0.5, stats_text, fontsize=10, family='monospace',
                    verticalalignment='center', bbox=dict(boxstyle='round', 
                    facecolor='wheat', alpha=0.5))
            
            # Add title
            report_fig.suptitle(f'CMaxTracker Motion Analysis Report\n{os.path.basename(self.file_path)}', 
                              fontsize=16, fontweight='bold')
            
            report_fig.savefig(file_path, dpi=150, bbox_inches='tight')
            plt.close(report_fig)
            
            messagebox.showinfo("Success", f"Report saved to:\n{file_path}")
            
        except Exception as e:
            messagebox.showerror("Error", f"Failed to generate report:\n{str(e)}")
            
    def generate_stats_text(self):
        """Generate statistics text"""
        if self.df is None:
            return "No data"
            
        unit = self.unit_name
        lines = []
        lines.append("=" * 60)
        lines.append("          MOTION DATA ANALYSIS REPORT")
        lines.append("=" * 60)
        lines.append("")
        lines.append(f"[File Information]")
        lines.append(f"  Filename: {os.path.basename(self.file_path)}")
        lines.append(f"  Data Points: {len(self.df)}")
        lines.append(f"  Time Span: {self.df['time_s'].max() - self.df['time_s'].min():.3f} seconds")
        lines.append("")
        lines.append(f"[Calibration Parameters]")
        lines.append(f"  Calibration Factor: {self.calib_var.get():.4f} um/px")
        lines.append(f"  Unit: {unit}")
        lines.append("")
        lines.append(f"[X-Axis Displacement]")
        lines.append(f"  Final: {self.df['displacement_x'].iloc[-1]:.4f} {unit}")
        lines.append(f"  Range: {self.df['displacement_x'].max() - self.df['displacement_x'].min():.4f} {unit}")
        lines.append(f"  Mean: {self.df['displacement_x'].mean():.4f} {unit}")
        lines.append("")
        lines.append(f"[Y-Axis Displacement]")
        lines.append(f"  Final: {self.df['displacement_y'].iloc[-1]:.4f} {unit}")
        lines.append(f"  Range: {self.df['displacement_y'].max() - self.df['displacement_y'].min():.4f} {unit}")
        lines.append(f"  Mean: {self.df['displacement_y'].mean():.4f} {unit}")
        lines.append("")
        lines.append(f"[Total Displacement]")
        lines.append(f"  Final: {self.df['total_displacement'].iloc[-1]:.4f} {unit}")
        lines.append(f"  Maximum: {self.df['total_displacement'].max():.4f} {unit}")
        lines.append("")
        
        if 'vx_pps' in self.df.columns:
            lines.append(f"[Velocity Statistics]")
            lines.append(f"  Vx Range: {self.df['vx_pps'].min():.1f} ~ {self.df['vx_pps'].max():.1f} px/s")
            lines.append(f"  Vy Range: {self.df['vy_pps'].min():.1f} ~ {self.df['vy_pps'].max():.1f} px/s")
            lines.append(f"  Max Speed: {self.df['speed_pps'].max():.1f} px/s")
            lines.append("")
            
        lines.append(f"[Event Statistics]")
        lines.append(f"  Average: {self.df['event_count'].mean():.0f}")
        lines.append(f"  Total: {self.df['event_count'].sum():.0f}")
        lines.append("")
        lines.append("=" * 60)
        lines.append(f"Generated: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
        lines.append("=" * 60)
        
        return '\n'.join(lines)
        
    def reset_params(self):
        """Reset parameters"""
        self.calib_var.set(self.default_params['spatial_resolution_um_per_px'])
        self.unit_var.set("um")
        self.speed_var.set(1.0)
        self.speed_label.config(text="1.0x")
        self.play_speed = 100
        
        if self.is_playing:
            self.stop_playback()
            
        if self.df is not None:
            self.current_index = 0
            self.time_slider.set(0)
            self.apply_calibration()
            
        messagebox.showinfo("Info", "Parameters reset to defaults")


def main():
    root = tk.Tk()
    app = MotionAnalyzerApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
