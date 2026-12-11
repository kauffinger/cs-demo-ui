// localStorage and sessionStorage throw where the browser blocks the site's cookies: then nothing is kept.
function store(open: () => Storage) {
  const attempt = <T>(use: (storage: Storage) => T, blocked: T): T => {
    try {
      return use(open());
    } catch {
      return blocked;
    }
  };
  return {
    get: (key: string) => attempt((s) => s.getItem(key), null),
    set: (key: string, value: string) => attempt((s) => s.setItem(key, value), undefined),
    remove: (key: string) => attempt((s) => s.removeItem(key), undefined),
  };
}

export const local = store(() => localStorage);
export const session = store(() => sessionStorage);
