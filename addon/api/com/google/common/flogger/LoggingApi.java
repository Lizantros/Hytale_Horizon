package com.google.common.flogger;

public interface LoggingApi {
    void log(String text);
    void log(String text, Object value);
}
