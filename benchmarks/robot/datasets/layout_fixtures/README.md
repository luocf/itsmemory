# Layout fixtures (generated)

Run:

```bash
python3 benchmarks/robot/generate_faceid_layout_fixtures.py
./scripts/run_robot_lab_path_dryrun.sh
```

Creates DigiFace/LFW/OULU/RFW **directory layouts** with tiny placeholder images for CI.
Not real faces. Lab hosts should point `FACEID_DATASETS_ROOT` at real downloads with the same folder names.
