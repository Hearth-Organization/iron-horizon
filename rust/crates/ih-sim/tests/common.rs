//! SimTests.cpp's Check: prints each check like the C++ ("ok  " / "FAIL", what, value) and counts the failures, so a
//! whole block runs and the test fails at its end with every miss listed.
#![allow(dead_code)]

pub struct Checks {
    failed: Vec<String>,
}

impl Checks {
    pub fn new() -> Self {
        Self { failed: vec![] }
    }
    pub fn check(&mut self, ok: bool, what: &str) {
        println!("{} {}", if ok { "ok  " } else { "FAIL" }, what);
        if !ok {
            self.failed.push(what.to_string());
        }
    }
    pub fn check_v(&mut self, ok: bool, what: &str, value: f64) {
        println!("{} {} ({:.3})", if ok { "ok  " } else { "FAIL" }, what, value);
        if !ok {
            self.failed.push(format!("{what} ({value:.3})"));
        }
    }
    pub fn done(self) {
        assert!(self.failed.is_empty(), "failed:\n  {}", self.failed.join("\n  "));
    }
}

pub fn mph(ms: f64) -> f64 {
    ms * 2.23694
}
