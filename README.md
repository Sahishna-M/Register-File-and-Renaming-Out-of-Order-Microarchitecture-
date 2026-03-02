## Superscalar Out-of-Order Register Renaming Unit
This repository contains a C++ implementation of a high-performance Register Renaming Unit, a core component of modern out-of-order execution pipelines. This project models the logic required to map architectural registers to a larger physical register pool, eliminating False Dependencies (WAW/WAR).

### 🛠️ Hardware Structures Modeled
Rename Map Table (RMT): Tracks the most recent physical register mappings for the Dispatch stage.

Architectural Map Table (AMT): Maintains the committed state of the processor for recovery.

Active List (ROB): A circular buffer managing instruction retirement and exception status.

Free List: A FIFO-based manager for available Physical Registers.

Physical Register File (PRF): Models the storage and ready-bit logic for data dependencies.

### ⚡ Key Technical Challenges
Superscalar Dispatch & Retirement: Handled complex logic for dispatching N instructions simultaneously, ensuring that dependencies within the same dispatch bundle were correctly identified and renamed.

Branch Recovery via Checkpointing: Implemented a state-restoration logic that captures the RMT and Free List head/tail pointers at the time of a branch. This ensures precise recovery without flushing the entire pipeline unnecessarily.

Resource Management: Developed stall logic for scenarios where the Free List is empty or the Active List is full, mimicking real-world hardware back-pressure.

### 📊 Performance & Validation
Validation: Verified using a cycle-accurate simulator provided by the ECE 721 (Advanced Microarchitecture) curriculum.

Metric: Successfully matched the Instruction Per Cycle (IPC) of a golden architectural reference model with <1% variance.
