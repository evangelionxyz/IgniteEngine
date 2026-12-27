import { useEffect, useState } from "react";
import { HashRouter, Navigate, Route, Routes } from "react-router-dom";
import { MotionConfig } from "framer-motion";
import { Header } from "./components/Header";
import { Footer } from "./components/Footer";
import { SearchDialog } from "./components/SearchDialog";
import { MobileNavDrawer } from "./components/MobileNavDrawer";
import { HomePage } from "./pages/HomePage";
import { DocsPage } from "./pages/DocsPage";

const STORAGE_KEY = "ignite-docs-color-scheme";

export function App() {
  const [searchOpen, setSearchOpen] = useState(false);
  const [menuOpen, setMenuOpen] = useState(false);

  // Sync color-scheme across tabs without retroactively deleting stored preference on OS change
  useEffect(() => {
    const onStorage = (e: StorageEvent) => {
      if (e.key !== STORAGE_KEY) return;
      const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
      if (!meta) return;
      const v = e.newValue;
      meta.content = v === "light" || v === "dark" ? v : "light dark";
    };
    window.addEventListener("storage", onStorage);
    return () => window.removeEventListener("storage", onStorage);
  }, []);

  // Global Ctrl+K / Cmd+K shortcut for search dialog
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "k") {
        e.preventDefault();
        setSearchOpen(true);
      }
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  const handleToggleTheme = () => {
    const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
    if (!meta) return;
    const osDark = window.matchMedia("(prefers-color-scheme: dark)").matches;
    const rendered =
      meta.content === "light" || meta.content === "dark"
        ? meta.content
        : osDark
          ? "dark"
          : "light";
    const target = rendered === "dark" ? "light" : "dark";
    const systemScheme = osDark ? "dark" : "light";

    if (target === systemScheme) {
      try {
        localStorage.removeItem(STORAGE_KEY);
      } catch {
        // ignore storage errors
      }
      meta.content = "light dark";
    } else {
      try {
        localStorage.setItem(STORAGE_KEY, target);
      } catch {
        // ignore storage errors
      }
      meta.content = target;
    }
  };

  return (
    <MotionConfig reducedMotion="user">
      <HashRouter>
        <div className="flex min-h-dvh flex-col bg-[var(--bg)] text-[var(--ink)]">
          <a className="skip-link" href="#main-content">
            Skip to main content
          </a>
          <Header
            onOpenSearch={() => setSearchOpen(true)}
            onOpenMenu={() => setMenuOpen(true)}
            onToggleTheme={handleToggleTheme}
          />

          <Routes>
            <Route path="/" element={<HomePage />} />
            <Route path="/docs" element={<Navigate to="/docs/overview" replace />} />
            <Route path="/docs/:slug" element={<DocsPage />} />
            <Route path="*" element={<Navigate to="/" replace />} />
          </Routes>

          <Footer />

          <SearchDialog open={searchOpen} onClose={() => setSearchOpen(false)} />
          <MobileNavDrawer open={menuOpen} onClose={() => setMenuOpen(false)} />
        </div>
      </HashRouter>
    </MotionConfig>
  );
}
