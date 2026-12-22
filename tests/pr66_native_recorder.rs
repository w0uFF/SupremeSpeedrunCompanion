//! Check the new recording manifest with the reviewed upstream parser and
//! loader planner. Never load the recorder into the synthetic host.
use std::{collections::HashMap, fs, path::Path};
use supreme_hook_config::{ModConfig, ModsState, save_mods_state, dll::{load_dll_plan, validate_x86_dll}};
use tempfile::tempdir;
#[test]
fn native_recorder_plan_is_opt_in() {
    let dir = tempdir().unwrap();
    let root = dir.path().join("ssc-native-recorder");
    fs::create_dir(&root).unwrap();
    let manifest = root.join("mod.json");
    fs::write(&manifest, include_bytes!("ssc_native_recorder.json")).unwrap();
    let (config, warnings) = ModConfig::load_from_path_with_warnings(&manifest).unwrap();
    assert!(warnings.is_empty(), "{warnings:?}");
    config.validate().unwrap();
    assert_eq!(config.parameters.len(),1);
    assert!(config.rules.is_empty());
    let dll=std::env::var_os("SSC_TEST_DLL").expect("absolute native recorder DLL");
    assert!(Path::new(&dll).is_absolute());
    let bytes=fs::read(&dll).unwrap();
    validate_x86_dll(&bytes).unwrap();
    fs::write(root.join("SSCRecorderNative.dll"),bytes).unwrap();
    let mut state=ModsState::default();
    state.active.order=vec!["ssc-native-recorder".into()];
    for (enabled,requested,expected) in [(false,true,0),(true,false,0),(true,true,1)] {
        state.active.enabled=if enabled {vec!["ssc-native-recorder".into()]} else {vec![]};
        state.active.configuration.insert("ssc-native-recorder".into(),HashMap::from([("recorder_enabled".into(),requested.into())]));
        save_mods_state(dir.path(),&state).unwrap();
        let(plan,errors)=load_dll_plan(dir.path()).unwrap();
        assert!(errors.is_empty(),"{errors:?}");
        assert_eq!(plan.len(),expected);
        if expected==1 {assert_eq!(plan[0].initialize.as_deref(),Some("SSCInitialize"));}
    }
    println!("Actual PR66 planner: recorder disabled / not requested / explicitly requested = 0 / 0 / 1.");
}
