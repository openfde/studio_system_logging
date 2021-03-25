extern crate logger;

#[test]
fn config_log_level() {
    let init_result = logger::init(
        logger::Config::default()
            .with_min_level(log::Level::Trace));

    assert_eq!(init_result, Ok(()));
    // Setting the level through the Config struct should impact both host and device
    assert_eq!(log::max_level(), log::LevelFilter::Trace);
}