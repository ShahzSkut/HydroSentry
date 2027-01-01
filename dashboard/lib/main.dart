import 'package:material_ui/material_ui.dart';

import 'dashboard_page.dart';
import 'theme.dart';

void main() {
  runApp(const HydroSentryApp());
}

class HydroSentryApp extends StatelessWidget {
  const HydroSentryApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'HydroSentry Live',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        brightness: Brightness.dark,
        fontFamily: 'HydroSans',
        scaffoldBackgroundColor: Palette.background,
        colorScheme: ColorScheme.fromSeed(
          seedColor: Palette.water,
          brightness: Brightness.dark,
        ),
      ),
      home: const DashboardPage(),
    );
  }
}
