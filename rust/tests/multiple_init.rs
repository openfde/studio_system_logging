extern crate logger;

#[test]
fn default_init() {
    let first_init = logger::init(Default::default());
    let second_init = logger::init(Default::default());

    assert_eq!(first_init, Ok(()));
    assert_eq!(second_init, Err("Logger already initialized"));
}