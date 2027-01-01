# The library in C calls these by their names, and it gives the JVM every function of a class at once: none may be missing.
-keep class io.github.osmait.blinky.Errors { public static void raise(int); }
-keep class io.github.osmait.blinky.Handle {
    public float measure(java.lang.String, int);
    native <methods>;
}
-keep class io.github.osmait.blinky.Library { native <methods>; }
-keepclassmembers class io.github.osmait.blinky.Raw { native <methods>; }
